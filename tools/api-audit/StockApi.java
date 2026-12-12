import java.io.*;
import java.util.*;
import java.util.zip.*;
import org.objectweb.asm.*;

/**
 * The Lua API of a Project Zomboid build, read from projectzomboid.jar without loading it.
 *
 * Usage: java -cp ASM.jar:. StockApi projectzomboid.jar OUTDIR
 * Writes OUTDIR/classes.tsv (exposed class, simple name, superclasses), OUTDIR/methods.tsv
 * (simple class name, method, return kind, static, descriptor, declaring class) for every public method an
 * exposed class has, inherited ones included, and OUTDIR/globals.tsv (Lua global name, return kind, descriptor).
 * Exposed classes are the ones LuaManager$Exposer names; globals are LuaManager$GlobalObject's @LuaMethod(global).
 * With a third argument it also writes that file: the compact table the bridge's stock API fallback reads
 * (C exposed-name owner-ids; M owner-id method kind static return; G global kind return), where kind is v void,
 * b boolean, n number, s string, l list, t Lua table, o other object, c constructor (Lua's Class.new).
 */
public final class StockApi {
    static final class Info {
        String name, superName;
        boolean ctor;
        String[] interfaces = new String[0];
        final List<String[]> methods = new ArrayList<>(); // name, descriptor, static
    }

    static final Map<String, Info> classes = new HashMap<>();

    public static void main(String[] args) throws IOException {
        Map<String, byte[]> raw = new HashMap<>();
        try (ZipInputStream zip = new ZipInputStream(new FileInputStream(args[0]))) {
            for (ZipEntry entry; (entry = zip.getNextEntry()) != null; ) {
                if (entry.getName().endsWith(".class"))
                    raw.put(entry.getName().substring(0, entry.getName().length() - 6), zip.readAllBytes());
            }
        }
        for (Map.Entry<String, byte[]> entry : raw.entrySet()) {
            Info info = new Info();
            new ClassReader(entry.getValue()).accept(new ClassVisitor(Opcodes.ASM9) {
                @Override public void visit(int version, int access, String name, String signature, String superName, String[] interfaces) {
                    info.name = name;
                    info.superName = superName;
                    if (interfaces != null) info.interfaces = interfaces;
                }
                @Override public MethodVisitor visitMethod(int access, String name, String descriptor, String signature, String[] exceptions) {
                    if ((access & Opcodes.ACC_PUBLIC) != 0 && name.equals("<init>")) info.ctor = true;
                    if ((access & Opcodes.ACC_PUBLIC) != 0 && !name.startsWith("<") && (access & Opcodes.ACC_SYNTHETIC) == 0)
                        info.methods.add(new String[]{name, descriptor, (access & Opcodes.ACC_STATIC) != 0 ? "static" : ""});
                    return null;
                }
            }, ClassReader.SKIP_CODE | ClassReader.SKIP_DEBUG | ClassReader.SKIP_FRAMES);
            classes.put(info.name, info);
        }

        Set<String> exposed = new TreeSet<>();
        new ClassReader(raw.get("zombie/Lua/LuaManager$Exposer")).accept(new ClassVisitor(Opcodes.ASM9) {
            @Override public MethodVisitor visitMethod(int access, String name, String descriptor, String signature, String[] exceptions) {
                return new MethodVisitor(Opcodes.ASM9) {
                    @Override public void visitLdcInsn(Object value) {
                        if (value instanceof Type && ((Type) value).getSort() == Type.OBJECT)
                            exposed.add(((Type) value).getInternalName());
                    }
                };
            }
        }, 0);

        File out = new File(args[1]);
        out.mkdirs();
        try (PrintWriter cls = new PrintWriter(new File(out, "classes.tsv"), "UTF-8");
             PrintWriter met = new PrintWriter(new File(out, "methods.tsv"), "UTF-8")) {
            for (String name : exposed) {
                Info info = classes.get(name);
                if (info == null) continue; // a JDK class such as java/util/ArrayList
                List<String> chain = new ArrayList<>();
                Map<String, String[]> seen = new TreeMap<>();
                collect(name, seen, chain, new HashSet<>());
                cls.println(dotted(name) + "\t" + simple(name) + "\t" + String.join(",", chain));
                for (String[] m : seen.values())
                    met.println(simple(name) + "\t" + m[0] + "\t" + kind(m[1]) + "\t" + m[2] + "\t" + m[1] + "\t" + m[3]);
            }
        }
        try (PrintWriter glo = new PrintWriter(new File(out, "globals.tsv"), "UTF-8")) {
            new ClassReader(raw.get("zombie/Lua/LuaManager$GlobalObject")).accept(new ClassVisitor(Opcodes.ASM9) {
                @Override public MethodVisitor visitMethod(int access, String name, String descriptor, String signature, String[] exceptions) {
                    String[] lua = {null};
                    boolean[] global = {false};
                    return new MethodVisitor(Opcodes.ASM9) {
                        @Override public AnnotationVisitor visitAnnotation(String type, boolean visible) {
                            if (!type.endsWith("/LuaMethod;")) return null;
                            return new AnnotationVisitor(Opcodes.ASM9) {
                                @Override public void visit(String key, Object value) {
                                    if (key.equals("name")) lua[0] = (String) value;
                                    if (key.equals("global")) global[0] = Boolean.TRUE.equals(value);
                                }
                            };
                        }
                        @Override public void visitEnd() {
                            if (lua[0] != null && global[0]) glo.println(lua[0] + "\t" + kind(descriptor) + "\t" + descriptor);
                        }
                    };
                }
            }, ClassReader.SKIP_CODE);
        }
        if (args.length > 2) compact(exposed, new File(args[2]), raw);
        System.out.println(exposed.size() + " exposed names, " + classes.size() + " classes read");
    }

    // Public methods of a class and everything it inherits from the jar; the most derived declaration wins.
    static void collect(String name, Map<String, String[]> seen, List<String> chain, Set<String> visited) {
        if (name == null || !visited.add(name)) return;
        Info info = classes.get(name);
        if (info == null) return;
        if (!chain.isEmpty() || true) chain.add(simple(name));
        for (String[] m : info.methods)
            seen.putIfAbsent(m[0] + m[1], new String[]{m[0], m[1], m[2], dotted(name)});
        collect(info.superName, seen, chain, visited);
        for (String iface : info.interfaces) collect(iface, seen, chain, visited);
    }

    static void compact(Set<String> exposed, File file, Map<String, byte[]> raw) throws IOException {
        Map<String, Integer> owners = new LinkedHashMap<>();
        StringBuilder rows = new StringBuilder();
        for (String name : exposed) {
            Info info = classes.get(name);
            if (info == null) continue;
            List<String> chain = new ArrayList<>();
            ancestry(name, chain, new HashSet<>());
            StringBuilder ids = new StringBuilder();
            for (String owner : chain) {
                if (!owners.containsKey(owner)) owners.put(owner, owners.size());
                ids.append(ids.length() == 0 ? "" : ",").append(owners.get(owner));
            }
            rows.append("C\t").append(simple(name)).append('\t').append(ids).append('\n');
        }
        for (Map.Entry<String, Integer> owner : owners.entrySet()) {
            Info info = classes.get(owner.getKey());
            Map<String, String[]> methods = new TreeMap<>();
            if (info.ctor && exposed.contains(owner.getKey()) && (access(raw.get(owner.getKey())) & Opcodes.ACC_ABSTRACT) == 0)
                methods.put("new", new String[]{"c", "1", simple(owner.getKey())});
            for (String[] m : info.methods) {
                String[] row = {compactKind(m[1]), m[2].isEmpty() ? "0" : "1", returned(m[1])};
                String[] old = methods.get(m[0]);
                if (old == null || (old[0].equals("v") && !row[0].equals("v"))) methods.put(m[0], row);
            }
            for (Map.Entry<String, String[]> m : methods.entrySet())
                rows.append("M\t").append(owner.getValue()).append('\t').append(m.getKey()).append('\t')
                    .append(String.join("\t", m.getValue())).append('\n');
        }
        new ClassReader(raw.get("zombie/Lua/LuaManager$GlobalObject")).accept(new ClassVisitor(Opcodes.ASM9) {
            @Override public MethodVisitor visitMethod(int access, String name, String descriptor, String signature, String[] exceptions) {
                String[] lua = {null};
                boolean[] global = {false};
                return new MethodVisitor(Opcodes.ASM9) {
                    @Override public AnnotationVisitor visitAnnotation(String type, boolean visible) {
                        if (!type.endsWith("/LuaMethod;")) return null;
                        return new AnnotationVisitor(Opcodes.ASM9) {
                            @Override public void visit(String key, Object value) {
                                if (key.equals("name")) lua[0] = (String) value;
                                if (key.equals("global")) global[0] = Boolean.TRUE.equals(value);
                            }
                        };
                    }
                    @Override public void visitEnd() {
                        if (lua[0] != null && global[0])
                            rows.append("G\t").append(lua[0]).append('\t').append(compactKind(descriptor)).append('\t')
                                .append(returned(descriptor)).append('\n');
                    }
                };
            }
        }, ClassReader.SKIP_CODE);
        try (Writer out = new OutputStreamWriter(new FileOutputStream(file), "UTF-8")) {
            out.write("# Build 42 Lua API for the PZ:RE bridge's stock fallback; generated by tools/api-audit/StockApi.java\n");
            out.write(rows.toString());
        }
    }

    static int access(byte[] bytes) { return bytes == null ? 0 : new ClassReader(bytes).getAccess(); }

    // The class and everything it inherits from the jar, most derived first, each once.
    static void ancestry(String name, List<String> chain, Set<String> visited) {
        if (name == null || !visited.add(name)) return;
        Info info = classes.get(name);
        if (info == null) return;
        chain.add(name);
        ancestry(info.superName, chain, visited);
        for (String iface : info.interfaces) ancestry(iface, chain, visited);
    }

    static String returned(String descriptor) {
        String ret = descriptor.substring(descriptor.indexOf(')') + 1);
        return ret.startsWith("L") ? simple(ret.substring(1, ret.length() - 1)) : "";
    }

    static String compactKind(String descriptor) {
        String ret = descriptor.substring(descriptor.indexOf(')') + 1);
        switch (ret) {
            case "Ljava/lang/String;": return "s";
            case "Ljava/lang/Boolean;": return "b";
            case "Ljava/lang/Double;": case "Ljava/lang/Float;": case "Ljava/lang/Integer;": case "Ljava/lang/Long;":
            case "Ljava/lang/Short;": case "Ljava/lang/Byte;": case "Ljava/lang/Number;": return "n";
            case "Ljava/util/ArrayList;": case "Ljava/util/List;": case "Ljava/util/Collection;": case "Ljava/util/LinkedList;":
            case "Ljava/util/Set;": case "Ljava/util/HashSet;": case "Ljava/util/Stack;": case "Ljava/util/Vector;": return "l";
            case "Lse/krka/kahlua/vm/KahluaTable;": return "t";
        }
        switch (ret.charAt(0)) {
            case 'V': return "v";
            case 'Z': return "b";
            case 'B': case 'S': case 'I': case 'J': case 'F': case 'D': return "n";
            case 'C': return "s";
            default: return "o";
        }
    }

    static String kind(String descriptor) {
        String ret = descriptor.substring(descriptor.indexOf(')') + 1);
        switch (ret.charAt(0)) {
            case 'V': return "void";
            case 'Z': return "boolean";
            case 'B': case 'S': case 'I': case 'J': case 'F': case 'D': return "number";
            case 'C': return "string";
            default: return ret.equals("Ljava/lang/String;") ? "string" : "object";
        }
    }

    static String simple(String name) { return name.substring(name.lastIndexOf('/') + 1).replace('$', '.'); }
    static String dotted(String name) { return name.replace('/', '.'); }
}
