package com.fadedmods.fjl.core.tools;

import com.fadedmods.fjl.transform.compat.LegacyGameCalls;
import org.objectweb.asm.ClassReader;
import org.objectweb.asm.ConstantDynamic;
import org.objectweb.asm.Handle;
import org.objectweb.asm.Opcodes;
import org.objectweb.asm.Type;
import org.objectweb.asm.tree.AnnotationNode;
import org.objectweb.asm.tree.ClassNode;
import org.objectweb.asm.tree.FieldInsnNode;
import org.objectweb.asm.tree.InvokeDynamicInsnNode;
import org.objectweb.asm.tree.LdcInsnNode;
import org.objectweb.asm.tree.MethodInsnNode;
import org.objectweb.asm.tree.MultiANewArrayInsnNode;
import org.objectweb.asm.tree.TypeInsnNode;

import java.io.IOException;
import java.io.InputStream;
import java.nio.file.Path;
import java.util.HashMap;
import java.util.HashSet;
import java.util.List;
import java.util.Map;
import java.util.Set;
import java.util.TreeSet;
import java.util.jar.JarFile;
import java.util.zip.ZipFile;

/** Resolves direct PZ and Kahlua bytecode references without loading classes or executing a plugin. */
public final class GameLinkageAudit {
    @FunctionalInterface
    public interface ClassResources {
        InputStream open(String resource) throws IOException;
    }

    public record Report(int classes, int members, List<String> unresolved, List<String> adapted) {}

    private record Member(String name, String descriptor, boolean method, boolean isStatic) {
        String kind() {
            return method ? "method" : "field";
        }
    }

    private final ClassResources resources;
    private final Map<String, ClassNode> classes = new HashMap<>();
    private final Set<String> types = new HashSet<>();
    private final Set<String> members = new HashSet<>();
    private final Set<String> unresolved = new TreeSet<>();

    private GameLinkageAudit(ClassResources resources) {
        this.resources = resources;
    }

    public static Report inspect(ClassResources resources, List<Path> plugins) throws IOException {
        return inspect(resources, plugins, LegacyGameCalls.NONE);
    }

    public static Report inspect(ClassResources resources, List<Path> plugins, LegacyGameCalls legacy) throws IOException {
        var audit = new GameLinkageAudit(resources);
        var adapted = new TreeSet<String>();
        for (Path plugin : plugins) {
            try (JarFile jar = new JarFile(plugin.toFile(), false, ZipFile.OPEN_READ, Runtime.version())) {
                var entries = jar.versionedStream().filter(entry -> entry.getName().endsWith(".class")).toList();
                for (var entry : entries) {
                    try (var stream = jar.getInputStream(entry)) {
                        ClassReader reader = legacy.isEmpty() ? new ClassReader(stream)
                                : new ClassReader(legacy.rewrite(stream.readAllBytes(), adapted::add));
                        audit.scanClass(reader);
                    }
                }
            }
        }
        return new Report(audit.types.size(), audit.members.size(), List.copyOf(audit.unresolved), List.copyOf(adapted));
    }

    private void scanClass(ClassReader reader) throws IOException {
        ClassNode node = new ClassNode();
        reader.accept(node, ClassReader.SKIP_DEBUG | ClassReader.SKIP_FRAMES);
        char[] buffer = new char[reader.getMaxStringLength()];
        for (int index = 1; index < reader.getItemCount(); index++) {
            int offset = reader.getItem(index);
            if (offset > 0 && reader.readByte(offset - 1) == 7) {
                named(reader.readUTF8(offset, buffer));
            }
        }
        annotations(node.visibleAnnotations);
        annotations(node.invisibleAnnotations);
        for (var field : node.fields) {
            type(Type.getType(field.desc));
            constant(field.value);
        }
        for (var method : node.methods) {
            type(Type.getMethodType(method.desc));
            annotations(method.visibleAnnotations);
            annotations(method.invisibleAnnotations);
            for (var block : method.tryCatchBlocks) {
                named(block.type);
            }
            for (var instruction : method.instructions) {
                if (instruction instanceof MethodInsnNode call) {
                    member(call.owner, new Member(call.name, call.desc, true, call.getOpcode() == Opcodes.INVOKESTATIC));
                } else if (instruction instanceof FieldInsnNode field) {
                    member(field.owner, new Member(field.name, field.desc, false,
                            field.getOpcode() == Opcodes.GETSTATIC || field.getOpcode() == Opcodes.PUTSTATIC));
                } else if (instruction instanceof TypeInsnNode typed) {
                    named(typed.desc);
                } else if (instruction instanceof MultiANewArrayInsnNode array) {
                    type(Type.getType(array.desc));
                } else if (instruction instanceof LdcInsnNode literal) {
                    constant(literal.cst);
                } else if (instruction instanceof InvokeDynamicInsnNode dynamic) {
                    type(Type.getMethodType(dynamic.desc));
                    constant(dynamic.bsm);
                    for (Object value : dynamic.bsmArgs) {
                        constant(value);
                    }
                }
            }
        }
    }

    private void type(Type type) throws IOException {
        switch (type.getSort()) {
            case Type.METHOD -> {
                for (Type argument : type.getArgumentTypes()) {
                    type(argument);
                }
                type(type.getReturnType());
            }
            case Type.ARRAY -> type(type.getElementType());
            case Type.OBJECT -> named(type.getInternalName());
            default -> { }
        }
    }

    private void named(String name) throws IOException {
        if (name == null) {
            return;
        }
        if (name.startsWith("[")) {
            type(Type.getType(name));
        } else if (gameType(name) && types.add(name) && read(name) == null) {
            unresolved.add("missing class " + name);
        }
    }

    private void member(String owner, Member member) throws IOException {
        named(owner);
        type(Type.getType(member.descriptor));
        if (!gameType(owner) || read(owner) == null) {
            return;
        }
        String signature = owner + "." + member.name + (member.method ? "" : ":") + member.descriptor;
        if (!members.add(signature + (member.isStatic ? " static" : " instance"))) {
            return;
        }
        Integer flags = resolve(owner, member, new HashSet<>());
        if (flags == null) {
            unresolved.add("missing " + member.kind() + " " + signature);
        } else if (((flags & Opcodes.ACC_STATIC) != 0) != member.isStatic) {
            unresolved.add("static/instance mismatch for " + member.kind() + " " + signature);
        }
    }

    private Integer resolve(String owner, Member member, Set<String> visited) throws IOException {
        if (!visited.add(owner)) {
            return null;
        }
        ClassNode node = read(owner);
        if (node == null) {
            return null;
        }
        var declared = member.method
                ? node.methods.stream().filter(method -> method.name.equals(member.name) && method.desc.equals(member.descriptor))
                        .findFirst().map(method -> method.access)
                : node.fields.stream().filter(field -> field.name.equals(member.name) && field.desc.equals(member.descriptor))
                        .findFirst().map(field -> field.access);
        if (declared.isPresent() || member.name.equals("<init>")) {
            return declared.orElse(null);
        }
        if (node.superName != null) {
            Integer flags = resolve(node.superName, member, visited);
            if (flags != null) {
                return flags;
            }
        }
        for (String parent : node.interfaces) {
            Integer flags = resolve(parent, member, visited);
            if (flags != null) {
                return flags;
            }
        }
        return null;
    }

    private ClassNode read(String name) throws IOException {
        if (classes.containsKey(name)) {
            return classes.get(name);
        }
        String resource = name + ".class";
        InputStream stream = resources.open(resource);
        if (stream == null) {
            stream = ClassLoader.getPlatformClassLoader().getResourceAsStream(resource);
        }
        ClassNode node = null;
        if (stream != null) {
            try (InputStream input = stream) {
                node = new ClassNode();
                new ClassReader(input).accept(node, ClassReader.SKIP_CODE | ClassReader.SKIP_FRAMES | ClassReader.SKIP_DEBUG);
            }
        }
        classes.put(name, node);
        return node;
    }

    private static boolean gameType(String name) {
        return name.startsWith("zombie/") || name.startsWith("se/krka/");
    }

    private void constant(Object value) throws IOException {
        if (value instanceof Type type) {
            type(type);
        } else if (value instanceof Handle handle) {
            int tag = handle.getTag();
            member(handle.getOwner(), new Member(handle.getName(), handle.getDesc(), tag > Opcodes.H_PUTSTATIC,
                    tag == Opcodes.H_GETSTATIC || tag == Opcodes.H_PUTSTATIC || tag == Opcodes.H_INVOKESTATIC));
        } else if (value instanceof ConstantDynamic dynamic) {
            type(Type.getType(dynamic.getDescriptor()));
            constant(dynamic.getBootstrapMethod());
            for (int index = 0; index < dynamic.getBootstrapMethodArgumentCount(); index++) {
                constant(dynamic.getBootstrapMethodArgument(index));
            }
        }
    }

    private void annotations(List<? extends AnnotationNode> nodes) throws IOException {
        if (nodes == null) {
            return;
        }
        for (AnnotationNode node : nodes) {
            type(Type.getType(node.desc));
            if (node.values != null) {
                for (int index = 1; index < node.values.size(); index += 2) {
                    annotationValue(node.values.get(index));
                }
            }
        }
    }

    private void annotationValue(Object value) throws IOException {
        constant(value);
        if (value instanceof AnnotationNode node) {
            annotations(List.of(node));
        } else if (value instanceof List<?> values) {
            for (Object nested : values) {
                annotationValue(nested);
            }
        } else if (value instanceof String[] enumeration) {
            type(Type.getType(enumeration[0]));
        }
    }
}
