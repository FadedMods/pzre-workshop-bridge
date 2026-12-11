package pzre.bridge;

import com.fadedmods.fjl.api.FJLLogger;
import com.google.gson.JsonParser;
import java.io.IOException;
import java.io.InputStreamReader;
import java.nio.charset.StandardCharsets;
import java.nio.file.Files;
import java.nio.file.Path;
import java.util.ArrayList;
import java.util.HashMap;
import java.util.HashSet;
import java.util.List;
import java.util.Map;
import java.util.Set;
import java.util.jar.JarFile;
import org.objectweb.asm.AnnotationVisitor;
import org.objectweb.asm.ClassReader;
import org.objectweb.asm.ClassVisitor;
import org.objectweb.asm.MethodVisitor;
import org.objectweb.asm.Opcodes;
import org.objectweb.asm.Type;
import org.objectweb.asm.tree.AnnotationNode;
import org.objectweb.asm.tree.ClassNode;

/** Reads direct patch declarations and the bridge's Java class resources without running mod code. */
final class PatchInventory {
    private static final String ANNOTATION = "Lme/zed_0xff/zombie_buddy/";
    private static final String MIXIN = "Lorg/spongepowered/asm/mixin/Mixin;";
    private static final String REDIRECT = "Lorg/spongepowered/asm/mixin/injection/Redirect;";
    private static final int SKIP = ClassReader.SKIP_CODE | ClassReader.SKIP_DEBUG | ClassReader.SKIP_FRAMES;
    private final FJLLogger log;
    private final List<String> rows = new ArrayList<>();
    private final Map<String, Set<String>> methods = new HashMap<>();

    private record Target(String advice, String target, String method) {}

    PatchInventory(FJLLogger log) {
        this.log = log;
        rows.add("mod\tadvice\ttarget\tmethod\tbridge-java-availability");
    }

    void inspect(String owner, Path archive, String javaPackage) {
        String prefix = javaPackage.replace('.', '/') + "/";
        var targets = new ArrayList<Target>();
        try (var jar = new JarFile(archive.toFile())) {
            var entries = jar.entries();
            while (entries.hasMoreElements()) {
                var entry = entries.nextElement();
                if (!entry.getName().startsWith(prefix) || !entry.getName().endsWith(".class")) continue;
                try (var input = jar.getInputStream(entry)) {
                    ClassReader reader = new ClassReader(input);
                    reader.accept(readerFor(reader.getClassName().replace('/', '.'), targets), SKIP);
                }
            }
        } catch (IOException | RuntimeException failure) {
            log.warn("Could not inspect direct patch targets for " + owner + ": " + failure.getMessage());
            return;
        }
        int missing = 0;
        for (Target target : targets) {
            String level = availability(target);
            if (!level.equals("method-present")) missing++;
            rows.add(String.join("\t", owner, target.advice(), target.target(), target.method(), level));
        }
        if (!targets.isEmpty())
            log.info(owner + " declares " + targets.size() + " direct patches. " + missing +
                    " have absent bridge classes or method names. See patch-targets.tsv.");
    }

    void write(Path path) {
        try {
            Files.write(path, rows);
        } catch (IOException failure) {
            log.warn("Could not save Java patch targets: " + failure.getMessage());
        }
    }

    static void requireFieldRedirects(Path archive, List<String> configs, String side) throws IOException {
        // Reject deterministic linkage failures before the config can affect another plugin's class loads.
        var targets = new HashMap<String, ClassNode>();
        try (var jar = new JarFile(archive.toFile())) {
            for (String config : configs) {
                var resource = jar.getJarEntry(config);
                if (resource == null) continue;
                try (var input = new InputStreamReader(jar.getInputStream(resource), StandardCharsets.UTF_8)) {
                    var json = JsonParser.parseReader(input).getAsJsonObject();
                    if (!json.has("required") || !json.get("required").getAsBoolean() ||
                            json.has("refmap") || json.has("plugin")) continue;
                    String prefix = json.get("package").getAsString().replace('.', '/') + "/";
                    for (String group : List.of("mixins", side)) {
                        if (!json.has(group)) continue;
                        for (var mixin : json.getAsJsonArray(group)) {
                            String name = mixin.getAsString();
                            var entry = jar.getJarEntry(prefix + name.replace('.', '/') + ".class");
                            if (entry == null) continue;
                            try (var bytes = jar.getInputStream(entry)) {
                                var node = new ClassNode();
                                new ClassReader(bytes).accept(node, SKIP);
                                requireFieldRedirects(node, config, name, targets);
                            }
                        }
                    }
                }
            }
        }
    }

    private static void requireFieldRedirects(ClassNode mixin, String config, String name,
                                              Map<String, ClassNode> targets) throws IOException {
        var declaration = annotation(mixin.invisibleAnnotations, MIXIN);
        if (declaration == null) declaration = annotation(mixin.visibleAnnotations, MIXIN);
        if (declaration == null) return;
        for (var method : mixin.methods) {
            var redirect = annotation(method.visibleAnnotations, REDIRECT);
            if (redirect == null) redirect = annotation(method.invisibleAnnotations, REDIRECT);
            if (redirect == null || !(annotationValue(redirect, "require") instanceof Integer count) || count <= 0 ||
                    !(annotationValue(redirect, "at") instanceof AnnotationNode point) ||
                    !"FIELD".equals(annotationValue(point, "value")) ||
                    !(annotationValue(point, "target") instanceof String selector) || !selector.startsWith("Lzombie/"))
                continue;
            int ownerEnd = selector.indexOf(';');
            int fieldEnd = selector.indexOf(':', ownerEnd + 1);
            if (ownerEnd < 0 || fieldEnd <= ownerEnd + 1) continue;
            String owner = selector.substring(1, ownerEnd);
            if (!worldTarget(List.of(declaration), owner)) continue;
            String field = selector.substring(ownerEnd + 1, fieldEnd);
            String descriptor = selector.substring(fieldEnd + 1);
            if (fieldMissing(owner, field, descriptor, targets, new HashSet<>()))
                throw new IOException("Required Mixin " + config + ":" + name + " needs field redirect " +
                        owner.replace('/', '.') + "." + field + " " + descriptor);
        }
    }

    private static boolean fieldMissing(String owner, String field, String descriptor,
                                        Map<String, ClassNode> targets, Set<String> visited) {
        if (owner == null || !visited.add(owner)) return true;
        var type = targets.computeIfAbsent(owner, PatchInventory::readTarget);
        if (type == null || type.fields.stream().anyMatch(candidate ->
                candidate.desc.equals(descriptor) && candidate.name.equals(field))) return false;
        for (String parent : type.interfaces) {
            if (!fieldMissing(parent, field, descriptor, targets, visited)) return false;
        }
        return fieldMissing(type.superName, field, descriptor, targets, visited);
    }

    private static ClassNode readTarget(String internalName) {
        try (var input = ClassLoader.getSystemResourceAsStream(internalName + ".class")) {
            if (input == null) return null;
            var node = new ClassNode();
            new ClassReader(input).accept(node, SKIP);
            return node;
        } catch (IOException failure) {
            return null;
        }
    }

    private static AnnotationNode annotation(List<AnnotationNode> annotations, String descriptor) {
        if (annotations == null) return null;
        return annotations.stream().filter(entry -> entry.desc.equals(descriptor)).findFirst().orElse(null);
    }

    private static Object annotationValue(AnnotationNode annotation, String key) {
        if (annotation.values == null) return null;
        for (int index = 0; index < annotation.values.size(); index += 2) {
            if (key.equals(annotation.values.get(index))) return annotation.values.get(index + 1);
        }
        return null;
    }

    static int worldHooks(Path archive, List<String> registered) throws IOException {
        int hooks = 0;
        try (var jar = new JarFile(archive.toFile())) {
            for (String config : registered) {
                var resource = jar.getJarEntry(config);
                if (resource == null) continue;
                try (var input = new InputStreamReader(jar.getInputStream(resource), StandardCharsets.UTF_8)) {
                    var json = JsonParser.parseReader(input).getAsJsonObject();
                    String prefix = json.get("package").getAsString().replace('.', '/') + "/";
                    for (String side : List.of("mixins", "client")) {
                        if (!json.has(side)) continue;
                        for (var mixin : json.getAsJsonArray(side)) {
                            var entry = jar.getJarEntry(prefix + mixin.getAsString().replace('.', '/') + ".class");
                            if (entry == null) continue;
                            try (var bytes = jar.getInputStream(entry)) {
                                var node = new ClassNode();
                                new ClassReader(bytes).accept(node, SKIP);
                                boolean world = worldTarget(node.visibleAnnotations, "zombie/iso/IsoWorld") ||
                                        worldTarget(node.invisibleAnnotations, "zombie/iso/IsoWorld");
                                boolean cell = worldTarget(node.visibleAnnotations, "zombie/iso/IsoCell") ||
                                        worldTarget(node.invisibleAnnotations, "zombie/iso/IsoCell");
                                boolean zombie = worldTarget(node.visibleAnnotations, "zombie/characters/IsoZombie") ||
                                        worldTarget(node.invisibleAnnotations, "zombie/characters/IsoZombie");
                                boolean character = worldTarget(node.visibleAnnotations, "zombie/characters/IsoGameCharacter") ||
                                        worldTarget(node.invisibleAnnotations, "zombie/characters/IsoGameCharacter");
                                if (world || cell || zombie || character) {
                                    for (var method : node.methods) {
                                        int declared = worldMethod(method.name + method.desc) |
                                                worldSelectors(method.visibleAnnotations) | worldSelectors(method.invisibleAnnotations);
                                        if (world) hooks |= declared & ~NativeWorldLifecycle.CHARACTER_PREUPDATE;
                                        if (cell) hooks |= declared & NativeWorldLifecycle.RENDER;
                                        if (zombie && (declared & NativeWorldLifecycle.UPDATE) != 0)
                                            hooks |= NativeWorldLifecycle.ZOMBIE_UPDATE;
                                        if (character) hooks |= declared & NativeWorldLifecycle.CHARACTER_PREUPDATE;
                                    }
                                }
                            }
                        }
                    }
                }
            }
        }
        return hooks;
    }

    private static boolean worldTarget(List<AnnotationNode> annotations, String targetName) {
        if (annotations == null) return false;
        for (var annotation : annotations) {
            if (!MIXIN.equals(annotation.desc) || annotation.values == null)
                continue;
            for (Object value : annotation.values) {
                if (!(value instanceof List<?> targets)) continue;
                for (Object target : targets) {
                    String name = target instanceof Type type ? type.getInternalName() : target.toString().replace('.', '/');
                    if (name.equals(targetName)) return true;
                }
            }
        }
        return false;
    }

    private static int worldMethod(String selector) {
        int owner = selector.indexOf(';');
        String method = selector.substring(owner + 1);
        int params = method.indexOf('(');
        if (params >= 0) {
            if (!method.substring(params).equals("()V")) return 0;
            method = method.substring(0, params);
        }
        return switch (method) {
            case "init" -> NativeWorldLifecycle.INIT;
            case "update" -> NativeWorldLifecycle.UPDATE;
            case "KillCell" -> NativeWorldLifecycle.CLOSE;
            case "render" -> NativeWorldLifecycle.RENDER;
            case "preupdate" -> NativeWorldLifecycle.CHARACTER_PREUPDATE;
            default -> 0;
        };
    }

    private static int worldSelectors(List<AnnotationNode> annotations) {
        if (annotations == null) return 0;
        int hooks = 0;
        for (var annotation : annotations) {
            if (!annotation.desc.startsWith("Lorg/spongepowered/asm/mixin/injection/") || annotation.values == null)
                continue;
            for (int index = 0; index < annotation.values.size(); index += 2) {
                if (!"method".equals(annotation.values.get(index))) continue;
                Object value = annotation.values.get(index + 1);
                List<?> selectors = value instanceof List<?> list ? list : List.of(value);
                for (Object selector : selectors) {
                    if (selector instanceof String name) hooks |= worldMethod(name);
                }
            }
        }
        return hooks;
    }

    private String availability(Target target) {
        Set<String> available = methods.computeIfAbsent(target.target(), PatchInventory::readMethods);
        if (available.isEmpty()) return "missing-class";
        return available.contains(target.method()) ? "method-present" : "missing-method";
    }

    private static Set<String> readMethods(String target) {
        String resource = target.replace('.', '/') + ".class";
        try (var input = ClassLoader.getSystemResourceAsStream(resource)) {
            if (input == null) return Set.of();
            var names = new HashSet<String>();
            names.add(""); // Distinguishes an existing marker type with no methods from an absent type.
            new ClassReader(input).accept(new ClassVisitor(Opcodes.ASM9) {
                @Override public MethodVisitor visitMethod(int flags, String name, String descriptor,
                                                           String signature, String[] exceptions) {
                    names.add(name);
                    return null;
                }
            }, SKIP);
            return names;
        } catch (IOException | RuntimeException failure) {
            return Set.of();
        }
    }

    private static ClassVisitor readerFor(String advice, List<Target> targets) {
        return new ClassVisitor(Opcodes.ASM9) {
            @Override public AnnotationVisitor visitAnnotation(String name, boolean visible) {
                if (!name.equals(ANNOTATION + "Patch;") && !name.equals(ANNOTATION + "annotations/Patch;"))
                    return null;
                return new AnnotationVisitor(Opcodes.ASM9) {
                    private String targetClass;
                    private String method;

                    @Override public void visit(String key, Object value) {
                        if (!(value instanceof String text)) return;
                        if (key.equals("className")) targetClass = text;
                        if (key.equals("methodName")) method = text;
                    }

                    @Override public void visitEnd() {
                        if (targetClass != null && !targetClass.isEmpty() && method != null && !method.isEmpty())
                            targets.add(new Target(advice, targetClass, method));
                    }
                };
            }
        };
    }
}
