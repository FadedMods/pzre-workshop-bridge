package com.fadedmods.fjl.core.compat.zombiebuddy;

import com.fadedmods.fjl.core.discovery.DiscoveredPlugin;
import com.fadedmods.fjl.transform.compat.LegacyGameCalls;
import net.bytebuddy.asm.Advice;
import net.bytebuddy.dynamic.ClassFileLocator;
import net.bytebuddy.pool.TypePool;
import net.bytebuddy.description.type.TypeDescription;
import org.objectweb.asm.ClassReader;
import org.objectweb.asm.ClassWriter;
import org.objectweb.asm.Opcodes;
import org.objectweb.asm.Type;
import org.objectweb.asm.commons.ClassRemapper;
import org.objectweb.asm.commons.Remapper;
import org.objectweb.asm.tree.*;

import java.io.IOException;
import java.util.*;
import java.util.jar.JarFile;

/** Converts the supported upstream annotation ABI to Byte Buddy without loading game classes. */
final class ZombieBuddyJar {
    static final String PREFIX = "me/zed_0xff/zombie_buddy/";
    static final String PATCH = "L" + PREFIX + "annotations/Patch";
    private static final String ADVICE = "Lnet/bytebuddy/asm/Advice$";
    private static final String DELEGATION = "Lnet/bytebuddy/implementation/bind/annotation/";
    static final String LUA_CLASS = "L" + PREFIX + "Exposer$LuaClass;";
    private static final Map<String, String> BINDINGS = Map.ofEntries(
            Map.entry("Return", "Return"), Map.entry("Thrown", "Thrown"), Map.entry("This", "This"),
            Map.entry("Argument", "Argument"), Map.entry("AllArguments", "AllArguments"),
            Map.entry("Local", "Local"), Map.entry("Field", "FieldValue"), Map.entry("FieldRW", "FieldValue"),
            Map.entry("NameMap", "FieldValue"), Map.entry("MemberHandle", "FieldValue"), Map.entry("VarHandle", "FieldValue"));
    record Binding(int index, String descriptor, boolean optional) {}
    record Signature(List<Binding> arguments, boolean exact, boolean allArguments, boolean empty) {}
    record VarHandleSpec(String field, String owner, String name, String type) {}
    record PatchSpec(String adviceClass, String targetClass, String methodName, boolean strict, boolean delegation,
                     List<Signature> signatures) {}
    final Map<String, byte[]> entries = new LinkedHashMap<>();
    final Map<String, byte[]> classes = new LinkedHashMap<>();
    final Map<String, byte[]> originalClasses = new LinkedHashMap<>();
    final List<PatchSpec> patches = new ArrayList<>();
    final Map<String, String> luaClasses = new LinkedHashMap<>();
    final Map<String, String> typeAliases = new LinkedHashMap<>();
    final List<String> compatibilityNotes = new ArrayList<>();
    String profile = "standard";
    boolean hasMain, hasPreMain, preload;

    static ZombieBuddyJar read(DiscoveredPlugin plugin) throws IOException {
        return read(plugin, ZombieBuddyJar.class.getClassLoader());
    }

    static ZombieBuddyJar read(DiscoveredPlugin plugin, ClassLoader resources) throws IOException {
        return read(plugin, resources, LegacyGameCalls.NONE);
    }

    static ZombieBuddyJar read(DiscoveredPlugin plugin, ClassLoader resources, LegacyGameCalls legacyGameCalls) throws IOException {
        ZombieBuddyMetadata metadata = plugin.getZombieBuddyMetadata();
        validateVersion(metadata.versionMin(), metadata.versionMax());
        ZombieBuddyJar result = new ZombieBuddyJar();
        Set<String> adapted = new TreeSet<>();
        result.preload=metadata.preload();
        try (JarFile jar = new JarFile(plugin.getJarPath().toFile())) {
            if (jar.getManifest() != null && "true".equalsIgnoreCase(jar.getManifest().getMainAttributes().getValue("ZB-Preload"))) {
                result.preload=true;
            }
            for (var entry : Collections.list(jar.entries())) {
                if (!entry.getName().endsWith(".class")) continue;
                ClassNode alias = new ClassNode();
                try (var input = jar.getInputStream(entry)) {
                    new ClassReader(input).accept(alias, ClassReader.SKIP_CODE | ClassReader.SKIP_DEBUG | ClassReader.SKIP_FRAMES);
                }
                AnnotationNode annotation = annotation(alias.visibleAnnotations, PATCH + "$TypeAlias;");
                if (annotation == null) annotation = annotation(alias.visibleAnnotations, "L" + PREFIX + "Patch$TypeAlias;");
                if (annotation != null) {
                    String target = string(annotation, "value", "").replace('.', '/');
                    if (target.isBlank()) throw new IOException("Empty @Patch.TypeAlias in " + alias.name);
                    result.typeAliases.put(alias.name, target);
                }
            }
            for (var entry : Collections.list(jar.entries())) {
                if (entry.isDirectory()) continue;
                String path = entry.getName();
                if (path.startsWith("META-INF/versions/")) throw new IOException("Multi-release compatibility JARs are unsupported");
                String upper = path.toUpperCase(Locale.ROOT);
                if (upper.equals("META-INF/MANIFEST.MF") || upper.endsWith(".SF") || upper.endsWith(".RSA") || upper.endsWith(".DSA")) continue;
                byte[] bytes;
                try (var input = jar.getInputStream(entry)) { bytes = input.readAllBytes(); }
                if (path.endsWith(".class")) {
                    if (result.typeAliases.containsKey(path.substring(0, path.length() - 6))) continue;
                    if (path.startsWith(PREFIX) || path.startsWith("net/bytebuddy/")) {
                        throw new IOException("Compatibility JAR bundles loader/API classes: " + path);
                    }
                    result.originalClasses.put(path.substring(0, path.length() - 6).replace('/', '.'), bytes);
                    bytes = legacyGameCalls.rewrite(result.convert(bytes, plugin, resources), adapted::add);
                    result.classes.put(path.substring(0, path.length() - 6).replace('/', '.'), bytes);
                }
                result.entries.put(path, bytes);
            }
        }
        if (!adapted.isEmpty()) result.compatibilityNotes.add("Adapted legacy game calls: " + adapted);
        ZombieBuddyProfiles.applyEfzClient(plugin, result);
        result.hasMain = result.classes.containsKey(metadata.packageName() + ".Main");
        if (result.hasMain) {
            ClassNode main = new ClassNode();
            new ClassReader(result.classes.get(metadata.packageName() + ".Main")).accept(main, ClassReader.SKIP_CODE);
            if (main.methods.stream().noneMatch(method -> method.name.equals("main")
                    && method.desc.equals("([Ljava/lang/String;)V") && (method.access & Opcodes.ACC_STATIC) != 0)) {
                throw new IOException("Main class has no static main(String[]) entrypoint");
            }
        }
        byte[] preMainBytes = result.classes.get(metadata.packageName() + ".PreMain");
        if (preMainBytes != null) {
            ClassNode preMain = new ClassNode();
            new ClassReader(preMainBytes).accept(preMain, ClassReader.SKIP_CODE);
            // Upstream treats this hook as optional. A class named PreMain may be a
            // helper or a patch container, even when the mod requests early loading.
            result.hasPreMain = preMain.methods.stream().anyMatch(method -> method.name.equals("premain")
                    && method.desc.equals("([Ljava/lang/String;)V") && (method.access & Opcodes.ACC_STATIC) != 0);
        }
        if (!result.hasMain && !(result.preload && result.hasPreMain) && result.patches.isEmpty() && result.luaClasses.isEmpty()) {
            throw new IOException("No Main, @Patch or @Exposer.LuaClass in javaPkgName " + metadata.packageName());
        }
        return result;
    }

    private byte[] convert(byte[] bytes, DiscoveredPlugin plugin, ClassLoader resources) throws IOException {
        String packageName = plugin.getZombieBuddyMetadata().packageName();
        boolean legacy = new String(bytes, java.nio.charset.StandardCharsets.ISO_8859_1).contains(PREFIX + "Patch");
        ClassNode node = new ClassNode();
        new ClassReader(bytes).accept(new ClassRemapper(node, new Remapper() {
            @Override public String map(String name) {
                if (typeAliases.containsKey(name)) return typeAliases.get(name);
                if (name.equals(PREFIX + "Patch") || name.startsWith(PREFIX + "Patch$")) {
                    return PREFIX + "annotations/" + name.substring(PREFIX.length());
                }
                return name;
            }
        }), 0);
        String appliedProfile = ZombieBuddyProfiles.adapt(plugin, bytes, node, compatibilityNotes, resources);
        if (appliedProfile != null) profile = appliedProfile;
        // Inlined advice executes in the target's package. Public helpers/fields must share
        // one system-loader definition rather than a second copy in a child loader.
        node.access = (node.access & ~(Opcodes.ACC_PRIVATE | Opcodes.ACC_PROTECTED)) | Opcodes.ACC_PUBLIC;
        for (FieldNode field : node.fields) field.access = (field.access & ~(Opcodes.ACC_PRIVATE | Opcodes.ACC_PROTECTED)) | Opcodes.ACC_PUBLIC;
        for (MethodNode method : node.methods) if (!method.name.equals("<clinit>")) {
            method.access = (method.access & ~(Opcodes.ACC_PRIVATE | Opcodes.ACC_PROTECTED)) | Opcodes.ACC_PUBLIC;
        }
        boolean inPackage = node.name.startsWith(packageName.replace('.', '/') + "/");
        AnnotationNode patch = annotation(node.visibleAnnotations, PATCH + ";");
        if (patch != null && !inPackage) throw new IOException("@Patch outside javaPkgName: " + node.name);
        AnnotationNode lua = annotation(node.visibleAnnotations, LUA_CLASS);
        if (lua != null && inPackage) luaClasses.put(node.name.replace('/', '.'), string(lua, "name", ""));
        boolean delegation = patch != null && !bool(patch, "isAdvice", true);
        List<Signature> signatures = new ArrayList<>();
        Map<String, String> resolvedNames = new LinkedHashMap<>();
        boolean[] needsNameMap = {false};
        List<VarHandleSpec> handles = new ArrayList<>();
        for (FieldNode field : node.fields) {
            rejectUnsupportedAnnotations(field.visibleAnnotations);
        }
        for (MethodNode method : node.methods) {
            remapRuntimeType(method.visibleAnnotations);
            AnnotationNode enter = annotation(method.visibleAnnotations, PATCH + "$OnEnter;");
            AnnotationNode exit = annotation(method.visibleAnnotations, PATCH + "$OnExit;");
            boolean advice = enter != null || exit != null;
            if (delegation && advice) throw new IOException("Delegation patch cannot contain advice methods: " + node.name);
            if (advice && patch == null) throw new IOException("Advice method without class @Patch: " + node.name);
            if (advice && (method.access & Opcodes.ACC_STATIC) == 0) throw new IOException("Advice must be static: " + node.name);
            if (delegation && method.name.equals(string(patch, "methodName", ""))) {
                if ((method.access & Opcodes.ACC_STATIC) == 0 || (method.access & (Opcodes.ACC_NATIVE | Opcodes.ACC_ABSTRACT)) != 0)
                    throw new IOException("MethodDelegation requires a concrete static replacement: " + node.name);
                signatures.add(signature(method));
                remapDelegation(method);
            } else if (advice) {
                signatures.add(signature(method));
                remapAdvice(node, patch, method, enter, exit, legacy, resolvedNames, needsNameMap, handles);
            } else {
                if ((node.access & Opcodes.ACC_INTERFACE) == 0) rejectUnsupportedAnnotations(method.visibleAnnotations);
                else if (method.visibleAnnotations != null) for (AnnotationNode annotation : method.visibleAnnotations) {
                    if (!Set.of(PATCH + "$Method;", PATCH + "$Field;", PATCH + "$FieldRW;").contains(annotation.desc)) {
                        rejectUnsupportedAnnotations(List.of(annotation));
                    }
                }
            }
            for (AbstractInsnNode instruction : method.instructions) {
                if (instruction instanceof MethodInsnNode call && call.owner.startsWith(PREFIX)) {
                    validateApiMethod(call.owner, call.name, call.desc);
                } else if (instruction instanceof FieldInsnNode field && field.owner.startsWith(PREFIX)) {
                    validateApiField(field.owner, field.name);
                }
            }
        }
        if (patch != null) {
            String target = string(patch, "className", "");
            String method = string(patch, "methodName", "");
            if (target.isBlank() || method.isBlank() || signatures.isEmpty()) throw new IOException("Incomplete @Patch: " + node.name);
            validateTargetName(target);
            if (method.contains("*") || method.contains("|") || method.contains("(")) throw new IOException("Patch method expression unsupported: " + method);
            if (delegation && signatures.size() != 1) throw new IOException("MethodDelegation requires one named replacement: " + node.name);
            patches.add(new PatchSpec(node.name.replace('/', '.'), target, method, bool(patch, "strictMatch", false), delegation, signatures));
            // Main methods in existing mods inspect their nested patch classes at runtime.
            // Keep the remapped class annotation, while only the FJL registry applies it.
        }
        if (needsNameMap[0]) addNameMap(node, resolvedNames);
        for (VarHandleSpec handle : handles) addVarHandle(node, handle);
        if (node.visibleAnnotations != null) rejectUnsupportedAnnotations(node.visibleAnnotations.stream()
                .filter(annotation -> annotation != patch).toList());
        ClassWriter writer = new ClassWriter(0);
        node.accept(new ClassRemapper(writer, new Remapper() {
            @Override public String map(String name) {
                if (name.startsWith(PREFIX) && loadApiClass(name) == null) {
                    throw new IllegalArgumentException("Unsupported ZombieBuddy API type: " + name);
                }
                return name;
            }
        }));
        return writer.toByteArray();
    }

    /** Bounded upstream isAdvice=false contract: a single named static replacement. */
    private static void remapDelegation(MethodNode method) throws IOException {
        rejectUnsupportedAnnotations(method.visibleAnnotations);
        int count = Type.getArgumentTypes(method.desc).length;
        if (method.visibleParameterAnnotations == null) {
            @SuppressWarnings("unchecked") List<AnnotationNode>[] array = new List[count];
            method.visibleParameterAnnotations = array;
        }
        int implicitIndex = 0;
        for (int i = 0; i < count; i++) {
            List<AnnotationNode> annotations = method.visibleParameterAnnotations[i];
            if (annotations == null) annotations = method.visibleParameterAnnotations[i] = new ArrayList<>();
            boolean bound = false;
            for (AnnotationNode annotation : annotations) {
                if (annotation.desc.equals(PATCH + "$RuntimeType;")) {
                    annotation.desc = DELEGATION + "RuntimeType;";
                    continue;
                }
                if (annotation.desc.startsWith(DELEGATION) || annotation.desc.startsWith(ADVICE))
                    throw new IOException("Direct Byte Buddy bindings in MethodDelegation are unsupported: " + annotation.desc);
                if (!annotation.desc.startsWith(PATCH + "$")) continue;
                String kind = annotation.desc.substring((PATCH + "$").length(), annotation.desc.length() - 1);
                if (!Set.of("This", "Argument", "AllArguments").contains(kind))
                    throw new IOException("Unsupported MethodDelegation binding: " + kind);
                if (bound || !bool(annotation, "readOnly", true) || bool(annotation, "optional", false))
                    throw new IOException("MethodDelegation requires one read-only, required binding per parameter");
                bound = true;
                remove(annotation, "readOnly"); remove(annotation, "optional");
                if (kind.equals("Argument") && value(annotation, "value", null) == null) put(annotation, "value", 0);
                annotation.desc = DELEGATION + kind + ";";
            }
            if (!bound) {
                AnnotationNode argument = new AnnotationNode(DELEGATION + "Argument;");
                argument.values = new ArrayList<>(List.of("value", implicitIndex++));
                annotations.add(argument);
            }
        }
    }

    private static Signature signature(MethodNode method) throws IOException {
        Type[] types = Type.getArgumentTypes(method.desc);
        List<Binding> bindings = new ArrayList<>();
        boolean explicit = false, all = false;
        int implicitIndex = 0;
        for (int i = 0; i < types.length; i++) {
            List<AnnotationNode> annotations = method.visibleParameterAnnotations == null ? null : method.visibleParameterAnnotations[i];
            AnnotationNode argument = annotation(annotations, PATCH + "$Argument;");
            if (argument == null) argument = annotation(annotations, ADVICE + "Argument;");
            if (argument != null) {
                explicit = true;
                int index = (Integer) value(argument, "value", 0);
                if (index < 0) throw new IOException("Negative @Patch.Argument index");
                bindings.add(new Binding(index, types[i].getDescriptor(), bool(argument, "optional", false)));
            } else if (annotation(annotations, PATCH + "$AllArguments;") != null
                    || annotation(annotations, ADVICE + "AllArguments;") != null) {
                all = true;
            } else if (annotations == null || annotations.stream().noneMatch(a ->
                    (a.desc.startsWith(PATCH + "$") && !a.desc.equals(PATCH + "$RuntimeType;"))
                            || a.desc.startsWith(ADVICE))) {
                bindings.add(new Binding(implicitIndex++, types[i].getDescriptor(), false));
            }
        }
        return new Signature(List.copyOf(bindings), !explicit, all, bindings.isEmpty());
    }

    private static void remapAdvice(ClassNode owner, AnnotationNode patch, MethodNode method, AnnotationNode enter,
                                    AnnotationNode exit, boolean legacy, Map<String, String> resolvedNames,
                                    boolean[] needsNameMap, List<VarHandleSpec> handles) throws IOException {
        if (enter != null) {
            boolean skip = bool(enter, "skipOn", false);
            enter.desc = Type.getDescriptor(Advice.OnMethodEnter.class);
            enter.values = skip ? new ArrayList<>(List.of("skipOn", Type.getType(Advice.OnNonDefaultValue.class))) : null;
        }
        if (exit != null) {
            exit.desc = Type.getDescriptor(Advice.OnMethodExit.class);
            if (exit.values != null) {
                for (int i = exit.values.size() - 2; i >= 0; i -= 2) {
                    Object value = exit.values.get(i + 1);
                    if (value instanceof Type type && type.getClassName().endsWith("Patch$NoException")) {
                        exit.values.remove(i + 1);
                        exit.values.remove(i);
                    }
                }
            }
        }
        rejectUnsupportedAnnotations(method.visibleAnnotations);
        Type[] types = Type.getArgumentTypes(method.desc);
        if (method.visibleParameterAnnotations == null) {
            @SuppressWarnings("unchecked") List<AnnotationNode>[] array = new List[types.length];
            method.visibleParameterAnnotations = array;
        }
        int implicitIndex = 0;
        for (int i = 0; i < types.length; i++) {
            List<AnnotationNode> list = method.visibleParameterAnnotations[i];
            if (list == null) list = method.visibleParameterAnnotations[i] = new ArrayList<>();
            // Upstream mods may use Byte Buddy parameter bindings directly, e.g.
            // Advice.Enter. Adding an implicit Argument would bind one parameter twice.
            boolean bound = list.stream().anyMatch(annotation -> annotation.desc.startsWith(ADVICE));
            for (AnnotationNode parameter : list) {
                if (!parameter.desc.startsWith(PATCH + "$")) continue;
                String kind = parameter.desc.substring((PATCH + "$").length(), parameter.desc.length() - 1);
                if (kind.equals("RuntimeType")) {
                    // Upstream uses Byte Buddy's RuntimeType marker for both advice/delegation.
                    // It is an assignment marker, not a second source binding for this parameter.
                    parameter.desc = DELEGATION + "RuntimeType;";
                    continue;
                }
                String mapped = BINDINGS.get(kind);
                if (mapped == null) throw new IOException("Unsupported @Patch parameter " + kind);
                bound = true;
                if (kind.equals("Argument") && value(parameter, "value", null) == null) put(parameter, "value", 0);
                if (kind.equals("NameMap")) {
                    parameter.values = new ArrayList<>(List.of("value", owner.name + "__fjlNameMap"));
                    mapped = "Local";
                    assignOwnField(method, i, owner.name, "__fjlNameMap", "Ljava/util/Map;");
                    needsNameMap[0] = true;
                }
                if (kind.equals("MemberHandle") || kind.equals("VarHandle")) {
                    if (!types[i].getDescriptor().equals("Ljava/lang/invoke/VarHandle;")) throw new IOException("Only VarHandle member binding is supported");
                    String target = string(parameter, "className", string(patch, "className", ""));
                    if (target.isEmpty()) target = string(patch, "className", "");
                    Object ownerType = value(parameter, "owner", null);
                    if (ownerType instanceof Type type && type.getSort() == Type.OBJECT) target = type.getClassName();
                    Object names = value(parameter, "name", value(parameter, "value", List.of()));
                    List<String> candidates = new ArrayList<>();
                    if (names instanceof List<?> handleNames) for (Object name : handleNames) candidates.add((String) name);
                    if (candidates.isEmpty() && parameterName(method, i) != null) candidates.add(parameterName(method, i));
                    if (candidates.isEmpty()) throw new IOException("MemberHandle needs a field name");
                    if (bool(parameter, "optional", false)) throw new IOException("Optional member handles are unsupported");
                    Object declared = value(parameter, "type", null);
                    if (!(declared instanceof Type type) || type.getSort() == Type.VOID) throw new IOException("VarHandle needs its field type");
                    String field = "__fjlVarHandle" + handles.size();
                    handles.add(new VarHandleSpec(field, target, resolveField(target, candidates), type.getDescriptor()));
                    parameter.values = new ArrayList<>(List.of("value", owner.name + field));
                    mapped = "Local";
                    assignOwnField(method, i, owner.name, field, "Ljava/lang/invoke/VarHandle;");
                }
                if (kind.equals("Field") || kind.equals("FieldRW")) {
                    Object field = value(parameter, "value", null);
                    if (field == null) field = value(parameter, "name", null);
                    List<String> candidates = new ArrayList<>();
                    if (field instanceof List<?> fields) for (Object name : fields) candidates.add((String) name);
                    else if (field instanceof String name) candidates.add(name);
                    if (candidates.isEmpty()) {
                        String parameterName = parameterName(method, i);
                        if (parameterName == null) throw new IOException("@Patch.Field needs a field name or parameter debug information");
                        candidates.add(parameterName);
                    }
                    if (bool(parameter, "optional", false)) throw new IOException("Optional @Patch.Field unsupported");
                    String target = string(patch, "className", "");
                    Object declaringType = value(parameter, "declaringType", null);
                    if (declaringType instanceof Type type && type.getSort() == Type.OBJECT) target = type.getClassName();
                    String resolved = resolveField(target, candidates);
                    resolvedNames.put(candidates.getFirst(), resolved);
                    String parameterName = parameterName(method, i);
                    if (parameterName != null) resolvedNames.put(parameterName, resolved);
                    put(parameter, "value", resolved);
                    if (value(parameter, "readOnly", null) == null) put(parameter, "readOnly", legacy && kind.equals("Field"));
                    remove(parameter, "name"); remove(parameter, "optional"); remove(parameter, "logicalName");
                }
                parameter.desc = "Lnet/bytebuddy/asm/Advice$" + mapped + ";";
            }
            if (!bound) {
                AnnotationNode argument = new AnnotationNode(Type.getDescriptor(Advice.Argument.class));
                argument.values = new ArrayList<>(List.of("value", implicitIndex++));
                list.add(argument);
            }
        }
    }

    private static String parameterName(MethodNode method, int parameter) {
        if (method.parameters != null && parameter < method.parameters.size()) return method.parameters.get(parameter).name;
        int slot = (method.access & Opcodes.ACC_STATIC) == 0 ? 1 : 0;
        Type[] arguments = Type.getArgumentTypes(method.desc);
        for (int i = 0; i < parameter; i++) slot += arguments[i].getSize();
        if (method.localVariables != null) for (LocalVariableNode local : method.localVariables) if (local.index == slot) return local.name;
        return null;
    }

    private static void assignOwnField(MethodNode method, int parameter, String owner, String field, String descriptor) {
        int slot = (method.access & Opcodes.ACC_STATIC) == 0 ? 1 : 0;
        Type[] arguments = Type.getArgumentTypes(method.desc);
        for (int i = 0; i < parameter; i++) slot += arguments[i].getSize();
        InsnList code = new InsnList();
        code.add(new FieldInsnNode(Opcodes.GETSTATIC, owner, field, descriptor));
        code.add(new VarInsnNode(Opcodes.ASTORE, slot));
        method.instructions.insert(code);
        method.maxStack = Math.max(1, method.maxStack);
    }

    private static String resolveField(String target, List<String> candidates) throws IOException {
        TypePool pool = TypePool.Default.of(ClassFileLocator.ForClassLoader.ofSystemLoader());
        TypePool.Resolution resolution = pool.describe(target);
        if (!resolution.isResolved()) throw new IOException("@Patch.Field target not found: " + target);
        for (String candidate : candidates) {
            TypeDescription type = resolution.resolve();
            while (type != null) {
                if (type.getDeclaredFields().stream().anyMatch(field -> field.getName().equals(candidate))) return candidate;
                type = type.getSuperClass() == null ? null : type.getSuperClass().asErasure();
            }
        }
        throw new IOException("No @Patch.Field alias exists on " + target + ": " + candidates);
    }

    private static void addNameMap(ClassNode owner, Map<String, String> names) {
        String descriptor = "Ljava/util/Map;";
        owner.fields.add(new FieldNode(Opcodes.ACC_PUBLIC | Opcodes.ACC_STATIC | Opcodes.ACC_FINAL,
                "__fjlNameMap", descriptor, null, null));
        MethodNode initializer = owner.methods.stream().filter(m -> m.name.equals("<clinit>")).findFirst().orElse(null);
        if (initializer == null) {
            initializer = new MethodNode(Opcodes.ACC_STATIC, "<clinit>", "()V", null, null);
            initializer.instructions.add(new InsnNode(Opcodes.RETURN));
            owner.methods.add(initializer);
        }
        InsnList code = new InsnList();
        code.add(new TypeInsnNode(Opcodes.NEW, "java/util/LinkedHashMap"));
        code.add(new InsnNode(Opcodes.DUP));
        code.add(new MethodInsnNode(Opcodes.INVOKESPECIAL, "java/util/LinkedHashMap", "<init>", "()V", false));
        for (var name : names.entrySet()) {
            code.add(new InsnNode(Opcodes.DUP));
            code.add(new LdcInsnNode(name.getKey()));
            code.add(new LdcInsnNode(name.getValue()));
            code.add(new MethodInsnNode(Opcodes.INVOKEINTERFACE, "java/util/Map", "put",
                    "(Ljava/lang/Object;Ljava/lang/Object;)Ljava/lang/Object;", true));
            code.add(new InsnNode(Opcodes.POP));
        }
        code.add(new MethodInsnNode(Opcodes.INVOKESTATIC, "java/util/Collections", "unmodifiableMap", "(Ljava/util/Map;)Ljava/util/Map;", false));
        code.add(new FieldInsnNode(Opcodes.PUTSTATIC, owner.name, "__fjlNameMap", descriptor));
        initializer.instructions.insert(code);
        initializer.maxStack = Math.max(4, initializer.maxStack);
    }

    private static void addVarHandle(ClassNode owner, VarHandleSpec handle) {
        String descriptor = "Ljava/lang/invoke/VarHandle;";
        owner.fields.add(new FieldNode(Opcodes.ACC_PUBLIC | Opcodes.ACC_STATIC | Opcodes.ACC_FINAL, handle.field(), descriptor, null, null));
        MethodNode initializer = owner.methods.stream().filter(m -> m.name.equals("<clinit>")).findFirst().orElse(null);
        if (initializer == null) {
            initializer = new MethodNode(Opcodes.ACC_STATIC, "<clinit>", "()V", null, null);
            initializer.instructions.add(new InsnNode(Opcodes.RETURN));
            owner.methods.add(initializer);
        }
        InsnList code = new InsnList();
        code.add(new LdcInsnNode(handle.owner())); code.add(new LdcInsnNode(handle.name())); code.add(new LdcInsnNode(handle.type()));
        code.add(new MethodInsnNode(Opcodes.INVOKESTATIC, "com/fadedmods/fjl/core/compat/zombiebuddy/ZombieBuddyRuntime", "resolveVarHandle",
                "(Ljava/lang/String;Ljava/lang/String;Ljava/lang/String;)Ljava/lang/invoke/VarHandle;", false));
        code.add(new FieldInsnNode(Opcodes.PUTSTATIC, owner.name, handle.field(), descriptor));
        initializer.instructions.insert(code);
        initializer.maxStack = Math.max(3, initializer.maxStack);
    }

    // Field reads are held to the same standard as method calls: the API class
    // must be loadable here (system-loader definition) and declare the field.
    private static void validateApiField(String owner, String name) throws IOException {
        Class<?> api = loadApiClass(owner);
        if (api != null) {
            for (var field : api.getFields()) if (field.getName().equals(name)) return;
        }
        throw new IOException("Unsupported ZombieBuddy API field: " + owner + "." + name);
    }

    // The loader core sits in an isolated loader; the provider API joins the
    // system loader at runtime, so look through every loader that can hold it.
    private static Class<?> loadApiClass(String owner) {
        String binary = owner.replace('/', '.');
        ClassLoader[] loaders = { ZombieBuddyJar.class.getClassLoader(),
            ClassLoader.getSystemClassLoader(), Thread.currentThread().getContextClassLoader() };
        for (ClassLoader loader : loaders) {
            if (loader == null) continue;
            try { return Class.forName(binary, false, loader); }
            catch (ClassNotFoundException ignored) { }
        }
        return null;
    }

    private static void validateApiMethod(String owner, String name, String descriptor) throws IOException {
        Class<?> api = loadApiClass(owner);
        if (api != null) {
            for (var method : api.getMethods()) {
                if (method.getName().equals(name) && Type.getMethodDescriptor(method).equals(descriptor)) return;
            }
            // Constructors are not in getMethods(); mods construct API value
            // types (e.g. KnownAuthors$AuthorEntry) directly.
            if (name.equals("<init>")) {
                for (var constructor : api.getConstructors()) {
                    StringBuilder candidate = new StringBuilder("(");
                    for (var parameter : constructor.getParameterTypes())
                        candidate.append(Type.getDescriptor(parameter));
                    if (candidate.append(")V").toString().equals(descriptor)) return;
                }
            }
        }
        throw new IOException("Unsupported ZombieBuddy API method: " + owner + "." + name + descriptor);
    }

    private static void remapRuntimeType(List<AnnotationNode> annotations) {
        if (annotations == null) return;
        for (AnnotationNode annotation : annotations) if (annotation.desc.equals(PATCH + "$RuntimeType;"))
            annotation.desc = DELEGATION + "RuntimeType;";
    }

    /** The selected-set validator must additionally establish game or admitted-mod ownership. */
    static void validateTargetName(String target) throws IOException {
        if (target == null || !target.matches("[A-Za-z_$][\\w$]*(\\.[A-Za-z_$][\\w$]*)+"))
            throw new IOException("Invalid ZombieBuddy patch target: " + target);
        for (String prefix : List.of("java.", "javax.", "jdk.", "sun.", "com.sun.",
                "me.zed_0xff.zombie_buddy.", "com.fadedmods.fjl.", "net.bytebuddy.",
                "org.objectweb.asm.", "org.spongepowered.")) {
            if (target.startsWith(prefix)) throw new IOException("Protected ZombieBuddy patch target: " + target);
        }
    }

    private static void rejectUnsupportedAnnotations(List<AnnotationNode> annotations) throws IOException {
        if (annotations == null) return;
        for (AnnotationNode node : annotations) {
            if (node.desc.startsWith("L" + PREFIX) && !node.desc.equals(LUA_CLASS) && !node.desc.equals(PATCH + "$Method;")) {
                throw new IOException("Unsupported ZombieBuddy annotation: " + node.desc);
            }
        }
    }

    static AnnotationNode annotation(List<AnnotationNode> list, String descriptor) {
        return list == null ? null : list.stream().filter(a -> a.desc.equals(descriptor)).findFirst().orElse(null);
    }
    private static Object value(AnnotationNode annotation, String name, Object fallback) {
        if (annotation.values != null) for (int i = 0; i < annotation.values.size(); i += 2) {
            if (annotation.values.get(i).equals(name)) return annotation.values.get(i + 1);
        }
        return fallback;
    }
    private static String string(AnnotationNode annotation, String key, String fallback) { return (String) value(annotation, key, fallback); }
    private static boolean bool(AnnotationNode annotation, String key, boolean fallback) { return (Boolean) value(annotation, key, fallback); }
    private static void put(AnnotationNode annotation, String key, Object value) {
        remove(annotation, key);
        if (annotation.values == null) annotation.values = new ArrayList<>();
        annotation.values.add(key); annotation.values.add(value);
    }
    private static void remove(AnnotationNode annotation, String key) {
        if (annotation.values == null) return;
        for (int i = 0; i < annotation.values.size(); i += 2) if (annotation.values.get(i).equals(key)) {
            annotation.values.remove(i + 1); annotation.values.remove(i); return;
        }
    }
    static void validateVersion(String minimum, String maximum) throws IOException {
        if (minimum != null && compareVersion(ZombieBuddyMetadata.COMPAT_VERSION, minimum) < 0
                || maximum != null && compareVersion(ZombieBuddyMetadata.COMPAT_VERSION, maximum) > 0) {
            throw new IOException("ZombieBuddy compatibility " + ZombieBuddyMetadata.COMPAT_VERSION
                    + " does not satisfy range " + minimum + " .. " + maximum);
        }
    }
    private static int compareVersion(String left, String right) throws IOException {
        if (!right.matches("[0-9]+(\\.[0-9]+){0,2}")) throw new IOException("Unsupported ZombieBuddy version range: " + right);
        String[] a = left.split("\\."), b = right.split("\\.");
        for (int i = 0; i < 3; i++) {
            int comparison = new java.math.BigInteger(i < a.length ? a[i] : "0")
                    .compareTo(new java.math.BigInteger(i < b.length ? b[i] : "0"));
            if (comparison != 0) return comparison;
        }
        return 0;
    }
}
