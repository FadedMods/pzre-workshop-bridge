package com.fadedmods.fjl.mixin;

import com.fadedmods.fjl.api.FJLCompatibilityException;
import com.fadedmods.fjl.api.FJLEnvironment;
import com.fadedmods.fjl.api.FJLGameBuild;
import com.fadedmods.fjl.api.FJLLogger;
import com.fadedmods.fjl.api.FJLVersion;
import com.fadedmods.fjl.api.PluginManifest;
import com.fadedmods.fjl.transform.StartupPayloadPolicy;
import com.google.gson.JsonArray;
import com.google.gson.JsonElement;
import com.google.gson.JsonObject;
import com.google.gson.JsonParser;
import org.objectweb.asm.ClassReader;
import org.objectweb.asm.Type;
import org.objectweb.asm.tree.AbstractInsnNode;
import org.objectweb.asm.tree.AnnotationNode;
import org.objectweb.asm.tree.ClassNode;
import org.objectweb.asm.tree.MethodInsnNode;
import org.objectweb.asm.tree.MethodNode;

import java.io.IOException;
import java.io.InputStream;
import java.io.InputStreamReader;
import java.nio.charset.StandardCharsets;
import java.util.ArrayList;
import java.util.LinkedHashSet;
import java.util.List;
import java.util.Set;
import java.util.jar.JarEntry;
import java.util.jar.JarFile;

/** Performs deterministic preflight checks without loading any target game class. */
final class MixinConfigValidator {

    private static final FJLVersion MINIMUM_MIXIN_VERSION = FJLVersion.parse("0.8.7");
    private static final String MIXIN_ANNOTATION = "Lorg/spongepowered/asm/mixin/Mixin;";
    private static final Set<String> SELECTOR_ANNOTATIONS = Set.of(
            "Lorg/spongepowered/asm/mixin/injection/Inject;",
            "Lorg/spongepowered/asm/mixin/injection/Redirect;",
            "Lorg/spongepowered/asm/mixin/injection/ModifyArg;",
            "Lorg/spongepowered/asm/mixin/injection/ModifyArgs;",
            "Lorg/spongepowered/asm/mixin/injection/ModifyVariable;",
            "Lorg/spongepowered/asm/mixin/injection/ModifyConstant;"
    );
    private static final Set<String> SAME_SIGNATURE_ANNOTATIONS = Set.of(
            "Lorg/spongepowered/asm/mixin/Overwrite;",
            "Lorg/spongepowered/asm/mixin/Shadow;"
    );

    private final FJLLogger logger;
    private final FJLGameBuild gameBuild;
    private final FJLEnvironment environment;
    private final ClassLoader gameClassLoader;
    private final StartupPayloadPolicy payloadPolicy;

    MixinConfigValidator(FJLLogger logger, FJLGameBuild gameBuild) {
        this(logger, gameBuild, FJLMixinRuntime.getEnvironment(), FJLMixinRuntime.getGameClassLoader());
    }

    MixinConfigValidator(FJLLogger logger, FJLGameBuild gameBuild,
                         FJLEnvironment environment, ClassLoader gameClassLoader) {
        this(logger, gameBuild, environment, gameClassLoader, null);
    }

    MixinConfigValidator(FJLLogger logger, FJLGameBuild gameBuild,
                         FJLEnvironment environment, ClassLoader gameClassLoader,
                         StartupPayloadPolicy payloadPolicy) {
        this.logger = logger;
        this.gameBuild = gameBuild;
        this.environment = environment;
        this.gameClassLoader = gameClassLoader;
        this.payloadPolicy = payloadPolicy;
    }

    Validation validate(JarFile pluginJar, PluginManifest manifest, String resource)
            throws IOException, FJLCompatibilityException {
        JarEntry configEntry = pluginJar.getJarEntry(resource);
        if (configEntry == null || configEntry.isDirectory()) {
            throw failure(manifest.getId(), resource, "<config>", "resource exists",
                    "Mixin config resource is missing from the plugin JAR");
        }
        JsonObject root;
        try (InputStream input = pluginJar.getInputStream(configEntry);
             InputStreamReader reader = new InputStreamReader(input, StandardCharsets.UTF_8)) {
            JsonElement parsed = JsonParser.parseReader(reader);
            if (!parsed.isJsonObject()) {
                throw new IllegalArgumentException("Mixin config root must be a JSON object");
            }
            root = parsed.getAsJsonObject();
        } catch (RuntimeException e) {
            throw failure(manifest.getId(), resource, "<config>", "valid JSON object",
                    "Invalid Mixin config: " + safeMessage(e), e);
        }

        boolean required = optionalBoolean(root, "required", false, manifest.getId(), resource);
        List<String> declaredBuilds = declaredBuilds(root, manifest.getId(), resource);
        validateMinimumVersion(root, manifest.getId(), resource);
        validateCompatibilityLevel(root, manifest.getId(), resource);
        validatePhase(root, manifest.getId(), resource);
        String mixinPackage = requiredString(root, "package", manifest.getId(), resource);
        if (!mixinPackage.matches("[A-Za-z_$][A-Za-z0-9_$]*(?:\\.[A-Za-z_$][A-Za-z0-9_$]*)*")) {
            throw failure(manifest.getId(), resource, "<config>", "valid Java package",
                    "Invalid Mixin package " + mixinPackage);
        }

        List<String> mixinClasses = selectedMixinClasses(root, environment);
        if (mixinClasses.isEmpty()) {
            String message = "Mixin config has no classes for side " + environment;
            if (required) {
                throw failure(manifest.getId(), resource, "<config>", "at least one side-appropriate mixin", message);
            }
            return skip(manifest, resource, declaredBuilds, message);
        }

        List<MixinClassData> mixins = new ArrayList<>();
        for (String relativeClass : mixinClasses) {
            if (!relativeClass.matches("[A-Za-z_$][A-Za-z0-9_$.]*(?:\\.[A-Za-z_$][A-Za-z0-9_$.]*)*")) {
                throw failure(manifest.getId(), resource, "<config>", "valid mixin class name",
                        "Invalid Mixin class entry " + relativeClass);
            }
            String binaryName = mixinPackage + "." + relativeClass;
            ClassNode mixinNode = readClass(pluginJar, binaryName);
            if (mixinNode == null) {
                throw failure(manifest.getId(), resource, binaryName, "class resource exists",
                        "Mixin class is missing from the plugin JAR");
            }
            Set<String> classTargets = extractTargets(mixinNode);
            if (classTargets.isEmpty()) {
                throw failure(manifest.getId(), resource, binaryName, "@Mixin target",
                        "Mixin class does not declare a target");
            }
            mixins.add(new MixinClassData(relativeClass, binaryName, mixinNode, classTargets));
        }

        List<String> omitted = new ArrayList<>();
        List<String> keptClasses = new ArrayList<>();
        Set<String> keptTargets = new LinkedHashSet<>();
        for (MixinClassData mixin : mixins) {
            String fatal = null;
            String omit = null;
            String fatalTarget = null;
            for (String target : mixin.targets()) {
                ClassNode targetNode = readClass(pluginJar, target);
                if (targetNode == null) {
                    fatalTarget = target;
                    fatal = "Target class not found without loading it: " + target;
                    break;
                }
                String mismatch = validateMethodSelectors(mixin.node(), targetNode);
                if (mismatch != null) {
                    fatalTarget = target;
                    fatal = mismatch;
                    break;
                }
                String injection = validateInjectionPoints(mixin.node(), targetNode);
                if (injection != null) {
                    omit = injection;
                    break;
                }
            }
            if (fatal != null) {
                if (required) {
                    int hash = fatal.indexOf('#');
                    throw failure(manifest.getId(), resource, fatalTarget,
                            hash < 0 ? "applicable mixin" : fatal.substring(hash + 1), fatal);
                }
                return skip(manifest, resource, declaredBuilds, fatal);
            }
            if (omit != null) {
                // The target method exists, but this injector's call site does not. Dropping
                // only this mixin keeps the rest of the config, including other plugins that
                // share the class. Failing the whole class definition here took Echoes down
                // when What A World's zombie cap no longer matched an installed IsoWorld.
                logger.warn("Omitting mixin " + mixin.relativeName() + " from " + resource
                        + " (" + manifest.getId() + "): " + omit);
                omitted.add(mixin.relativeName());
                continue;
            }
            keptClasses.add(mixin.relativeName());
            keptTargets.addAll(mixin.targets());
        }
        if (keptClasses.isEmpty()) {
            String message = omitted.isEmpty()
                    ? "Mixin config has no classes for side " + environment
                    : "Every mixin in " + resource + " lost its injection point";
            if (required) {
                throw failure(manifest.getId(), resource, "<config>", "at least one applicable mixin", message);
            }
            return skip(manifest, resource, declaredBuilds, message);
        }

        return new Validation(new ValidatedConfig(
                manifest.getId(), resource, required, List.copyOf(keptClasses), List.copyOf(keptTargets),
                List.copyOf(omitted)), null);
    }

    /**
     * Optional configs may declare the game builds they were written for with a
     * top-level {@code "fjlBuilds": ["42.20.*", ...]} array (ignored by Mixin and by
     * older FJL). The config is always attempted; when it does not apply and the
     * running build is outside its declared builds, it is an expected version
     * variant, reported separately at INFO instead of as a skipped hook.
     */
    private Validation skip(PluginManifest manifest, String resource, List<String> declaredBuilds, String reason) {
        if (isVariantForOtherBuild(declaredBuilds)) {
            logger.info("Optional Mixin variant " + resource + " from " + manifest.getId()
                    + " is not for game build " + gameBuild.getVersion() + " (declared for " + declaredBuilds
                    + "); a sibling config covers this build: " + reason);
            return new Validation(null, reason, true);
        }
        logger.warn("Skipping optional Mixin config " + resource + " from " + manifest.getId()
                + ": " + reason);
        return new Validation(null, reason);
    }

    boolean isVariantForOtherBuild(List<String> declaredBuilds) {
        if (declaredBuilds.isEmpty() || gameBuild == null || "unknown".equals(gameBuild.getRaw())
                || "0.0.0".equals(gameBuild.getVersion())) {
            return false;
        }
        for (String pattern : declaredBuilds) {
            if (gameBuild.matches(pattern)) {
                return false;
            }
        }
        return true;
    }

    private List<String> declaredBuilds(JsonObject root, String pluginId, String resource)
            throws FJLCompatibilityException {
        if (!root.has("fjlBuilds")) {
            return List.of();
        }
        JsonElement value = root.get("fjlBuilds");
        if (!value.isJsonArray()) {
            throw failure(pluginId, resource, "<config>", "fjlBuilds string array",
                    "Mixin config fjlBuilds must be an array of build patterns");
        }
        List<String> builds = new ArrayList<>();
        for (JsonElement element : value.getAsJsonArray()) {
            if (!element.isJsonPrimitive() || !element.getAsJsonPrimitive().isString()
                    || !element.getAsString().trim().matches("[0-9*][0-9.*]*")) {
                throw failure(pluginId, resource, "<config>", "fjlBuilds string array",
                        "Invalid fjlBuilds entry " + element);
            }
            builds.add(element.getAsString().trim());
        }
        return List.copyOf(builds);
    }

    private ClassNode readClass(JarFile pluginJar, String binaryName) throws IOException {
        String resource = binaryName.replace('.', '/') + ".class";
        // Guarded stock selection precedes loose overrides, exactly as at runtime.
        InputStream selected = InstalledClassOverrideLookup.openSelectedOverride(binaryName, payloadPolicy);
        if (selected != null) {
            try (InputStream input = selected) {
                return readNode(input);
            }
        }
        JarEntry local = pluginJar.getJarEntry(resource);
        if (local != null && !local.isDirectory()) {
            try (InputStream input = pluginJar.getInputStream(local)) {
                return readNode(input);
            }
        }
        ClassLoader gameLoader = gameClassLoader;
        InputStream external = gameLoader.getResourceAsStream(resource);
        if (external == null && gameLoader != ClassLoader.getSystemClassLoader()) {
            external = ClassLoader.getSystemResourceAsStream(resource);
        }
        if (external == null) {
            return null;
        }
        try (InputStream input = external) {
            return readNode(input);
        }
    }

    private static ClassNode readNode(InputStream input) throws IOException {
        ClassNode node = new ClassNode();
        new ClassReader(input).accept(node, ClassReader.SKIP_DEBUG | ClassReader.SKIP_FRAMES);
        return node;
    }

    private static Set<String> extractTargets(ClassNode mixinNode) {
        AnnotationNode annotation = findAnnotation(mixinNode.visibleAnnotations, MIXIN_ANNOTATION);
        if (annotation == null) {
            annotation = findAnnotation(mixinNode.invisibleAnnotations, MIXIN_ANNOTATION);
        }
        Set<String> targets = new LinkedHashSet<>();
        if (annotation == null || annotation.values == null) {
            return targets;
        }
        Object values = annotationValue(annotation, "value");
        if (values instanceof List<?> list) {
            for (Object value : list) {
                if (value instanceof Type type) {
                    targets.add(type.getClassName());
                }
            }
        } else if (values instanceof Type type) {
            targets.add(type.getClassName());
        }
        Object strings = annotationValue(annotation, "targets");
        if (strings instanceof List<?> list) {
            for (Object value : list) {
                if (value instanceof String target && !target.isBlank()) {
                    targets.add(target.replace('/', '.'));
                }
            }
        } else if (strings instanceof String target && !target.isBlank()) {
            targets.add(target.replace('/', '.'));
        }
        return targets;
    }

    /**
     * @return a reason to drop this mixin class, or null when every declared invoke site exists.
     * HEAD, RETURN and other point types are left to Mixin.
     */
    private static String validateInjectionPoints(ClassNode mixin, ClassNode target) {
        for (MethodNode method : mixin.methods) {
            for (AnnotationNode annotation : annotations(method)) {
                if (!SELECTOR_ANNOTATIONS.contains(annotation.desc)) {
                    continue;
                }
                for (AnnotationNode at : atAnnotations(annotation)) {
                    String kind = stringValue(annotationValue(at, "value"));
                    if (kind == null || !kind.startsWith("INVOKE")) {
                        continue;
                    }
                    String invoke = stringValue(annotationValue(at, "target"));
                    if (invoke == null) {
                        return "Mixin injector " + mixin.name.replace('/', '.') + "#" + method.name
                                + " INVOKE point is missing its target";
                    }
                    InvokeTarget parsed = InvokeTarget.parse(invoke);
                    if (parsed == null) {
                        return "Mixin INVOKE target must be an owner, name and descriptor: " + invoke;
                    }
                    Object ordinalValue = annotationValue(at, "ordinal");
                    int ordinal = ordinalValue instanceof Number number ? number.intValue() : 0;
                    if (ordinal < 0) {
                        continue;
                    }
                    for (String selector : stringValues(annotationValue(annotation, "method"))) {
                        MethodSelector methodSelector = MethodSelector.parse(selector);
                        if (methodSelector == null) {
                            continue;
                        }
                        MethodNode targetMethod = findMethod(target, methodSelector.name(), methodSelector.descriptor());
                        int found = targetMethod == null ? 0 : countInvokes(targetMethod, parsed);
                        if (found <= ordinal) {
                            return "Injection point not found: " + target.name.replace('/', '.') + "#"
                                    + methodSelector.name() + methodSelector.descriptor()
                                    + " has " + found + " " + invoke + " (ordinal " + ordinal + ")";
                        }
                    }
                }
            }
        }
        return null;
    }

    private static int countInvokes(MethodNode method, InvokeTarget target) {
        if (method.instructions == null) {
            return 0;
        }
        int count = 0;
        for (AbstractInsnNode insn = method.instructions.getFirst(); insn != null; insn = insn.getNext()) {
            if (insn instanceof MethodInsnNode call
                    && call.owner.equals(target.owner())
                    && call.name.equals(target.name())
                    && call.desc.equals(target.descriptor())) {
                count++;
            }
        }
        return count;
    }

    private static MethodNode findMethod(ClassNode node, String name, String descriptor) {
        for (MethodNode method : node.methods) {
            if (method.name.equals(name) && method.desc.equals(descriptor)) {
                return method;
            }
        }
        return null;
    }

    private static List<AnnotationNode> atAnnotations(AnnotationNode inject) {
        Object at = annotationValue(inject, "at");
        if (at instanceof AnnotationNode node) {
            return List.of(node);
        }
        if (at instanceof List<?> list) {
            List<AnnotationNode> nodes = new ArrayList<>();
            for (Object item : list) {
                if (item instanceof AnnotationNode node) {
                    nodes.add(node);
                }
            }
            return nodes;
        }
        return List.of();
    }

    private static String stringValue(Object value) {
        return value instanceof String text && !text.isBlank() ? text : null;
    }

    private static String validateMethodSelectors(ClassNode mixin, ClassNode target) {
        for (MethodNode method : mixin.methods) {
            for (AnnotationNode annotation : annotations(method)) {
                if (SELECTOR_ANNOTATIONS.contains(annotation.desc)) {
                    List<String> selectors = stringValues(annotationValue(annotation, "method"));
                    if (selectors.isEmpty()) {
                        return "Mixin injector " + mixin.name.replace('/', '.') + "#" + method.name
                                + method.desc + " must declare an explicit target method descriptor";
                    }
                    for (String selector : selectors) {
                        MethodSelector parsed = MethodSelector.parse(selector);
                        if (parsed == null) {
                            return "Mixin selector must use exact name and JVM descriptor: " + selector;
                        }
                        if (!hasMethod(target, parsed.name(), parsed.descriptor())) {
                            return "Target method not found: " + target.name.replace('/', '.') + "#"
                                    + parsed.name() + parsed.descriptor();
                        }
                    }
                } else if (SAME_SIGNATURE_ANNOTATIONS.contains(annotation.desc)
                        && !hasMethod(target, method.name, method.desc)) {
                    return "Target method not found: " + target.name.replace('/', '.') + "#"
                            + method.name + method.desc;
                }
            }
        }
        return null;
    }

    private static List<AnnotationNode> annotations(MethodNode method) {
        List<AnnotationNode> result = new ArrayList<>();
        if (method.visibleAnnotations != null) {
            result.addAll(method.visibleAnnotations);
        }
        if (method.invisibleAnnotations != null) {
            result.addAll(method.invisibleAnnotations);
        }
        return result;
    }

    private static boolean hasMethod(ClassNode node, String name, String descriptor) {
        return node.methods.stream().anyMatch(method -> method.name.equals(name) && method.desc.equals(descriptor));
    }

    private static AnnotationNode findAnnotation(List<AnnotationNode> annotations, String descriptor) {
        if (annotations == null) {
            return null;
        }
        return annotations.stream().filter(annotation -> descriptor.equals(annotation.desc)).findFirst().orElse(null);
    }

    private static Object annotationValue(AnnotationNode annotation, String key) {
        if (annotation.values == null) {
            return null;
        }
        for (int index = 0; index + 1 < annotation.values.size(); index += 2) {
            if (key.equals(annotation.values.get(index))) {
                return annotation.values.get(index + 1);
            }
        }
        return null;
    }

    private static List<String> stringValues(Object value) {
        if (value instanceof String text) {
            return List.of(text);
        }
        if (value instanceof List<?> list) {
            List<String> strings = new ArrayList<>();
            for (Object element : list) {
                if (element instanceof String text) {
                    strings.add(text);
                }
            }
            return strings;
        }
        return List.of();
    }

    private static List<String> selectedMixinClasses(JsonObject root, FJLEnvironment environment) {
        List<String> classes = new ArrayList<>(optionalStringArray(root, "mixins"));
        if (environment == FJLEnvironment.CLIENT) {
            classes.addAll(optionalStringArray(root, "client"));
        } else if (environment == FJLEnvironment.SERVER) {
            classes.addAll(optionalStringArray(root, "server"));
        }
        return List.copyOf(classes);
    }

    private static List<String> optionalStringArray(JsonObject root, String field) {
        if (!root.has(field) || root.get(field).isJsonNull()) {
            return List.of();
        }
        if (!root.get(field).isJsonArray()) {
            throw new IllegalArgumentException("Mixin config " + field + " must be an array");
        }
        List<String> values = new ArrayList<>();
        JsonArray array = root.getAsJsonArray(field);
        for (JsonElement element : array) {
            if (!element.isJsonPrimitive() || !element.getAsJsonPrimitive().isString()
                    || element.getAsString().isBlank()) {
                throw new IllegalArgumentException("Mixin config " + field + " must contain nonblank strings");
            }
            values.add(element.getAsString());
        }
        return values;
    }

    private boolean optionalBoolean(
            JsonObject root, String field, boolean defaultValue, String pluginId, String resource)
            throws FJLCompatibilityException {
        if (!root.has(field) || root.get(field).isJsonNull()) {
            return defaultValue;
        }
        if (!root.get(field).isJsonPrimitive() || !root.get(field).getAsJsonPrimitive().isBoolean()) {
            throw failure(pluginId, resource, "<config>", "boolean " + field,
                    "Mixin config " + field + " must be boolean");
        }
        return root.get(field).getAsBoolean();
    }

    private String requiredString(JsonObject root, String field, String pluginId, String resource)
            throws FJLCompatibilityException {
        if (!root.has(field) || !root.get(field).isJsonPrimitive()
                || !root.get(field).getAsJsonPrimitive().isString()
                || root.get(field).getAsString().isBlank()) {
            throw failure(pluginId, resource, "<config>", "nonblank " + field,
                    "Mixin config is missing " + field);
        }
        return root.get(field).getAsString();
    }

    private void validateMinimumVersion(JsonObject root, String pluginId, String resource)
            throws FJLCompatibilityException {
        String value = requiredString(root, "minVersion", pluginId, resource);
        FJLVersion parsed;
        try {
            parsed = FJLVersion.parse(value);
        } catch (RuntimeException e) {
            throw failure(pluginId, resource, "<config>", ">=0.8.7",
                    "Invalid Mixin minVersion " + value);
        }
        if (parsed.compareTo(MINIMUM_MIXIN_VERSION) < 0) {
            throw failure(pluginId, resource, "<config>", ">=0.8.7",
                    "Mixin minVersion must be at least 0.8.7");
        }
    }

    private void validateCompatibilityLevel(JsonObject root, String pluginId, String resource)
            throws FJLCompatibilityException {
        String value = requiredString(root, "compatibilityLevel", pluginId, resource);
        if (!value.matches("JAVA_(?:17|18|19|20|21|22|23|24|25)")) {
            throw failure(pluginId, resource, "<config>", "JAVA_17..JAVA_25",
                    "Unsupported Mixin compatibilityLevel " + value);
        }
    }

    private void validatePhase(JsonObject root, String pluginId, String resource)
            throws FJLCompatibilityException {
        String value = requiredString(root, "target", pluginId, resource);
        if (!value.equals("PREINIT") && !value.equals("@env(PREINIT)")) {
            throw failure(pluginId, resource, "<config>", "@env(PREINIT)",
                    "FJL Mixin configs must target the premain registration phase with "
                            + "target=@env(PREINIT)");
        }
    }

    private FJLCompatibilityException failure(
            String pluginId, String config, String targetClass, String expected, String message) {
        return failure(pluginId, config, targetClass, expected, message, gameBuild);
    }

    private FJLCompatibilityException failure(
            String pluginId,
            String config,
            String targetClass,
            String expected,
            String message,
            Throwable cause
    ) {
        return new FJLCompatibilityException(
                message + " (config=" + config + ")",
                cause,
                pluginId,
                targetClass,
                "<mixin-preflight>",
                expected,
                gameBuild.getRaw()
        );
    }

    private static FJLCompatibilityException failure(
            String pluginId,
            String config,
            String targetClass,
            String expected,
            String message,
            FJLGameBuild build
    ) {
        return new FJLCompatibilityException(
                message + " (config=" + config + ")",
                pluginId,
                targetClass,
                "<mixin-preflight>",
                expected,
                build.getRaw()
        );
    }

    private static String safeMessage(Throwable throwable) {
        String message = throwable.getMessage();
        return message == null || message.isBlank() ? throwable.getClass().getSimpleName() : message;
    }

    record Validation(ValidatedConfig config, String skipReason, boolean notApplicable) {
        Validation(ValidatedConfig config, String skipReason) {
            this(config, skipReason, false);
        }
    }

    record ValidatedConfig(
            String pluginId,
            String resource,
            boolean failClosed,
            List<String> mixinClasses,
            List<String> targetClasses,
            List<String> omittedMixinClasses
    ) {
    }

    private record MixinClassData(String relativeName, String binaryName, ClassNode node, Set<String> targets) {
    }

    private record InvokeTarget(String owner, String name, String descriptor) {
        static InvokeTarget parse(String raw) {
            if (raw == null || !raw.startsWith("L")) {
                return null;
            }
            int semi = raw.indexOf(';');
            int paren = raw.indexOf('(', semi + 1);
            if (semi < 2 || paren < 0 || paren == semi + 1 || raw.indexOf(')', paren) < 0) {
                return null;
            }
            return new InvokeTarget(raw.substring(1, semi), raw.substring(semi + 1, paren), raw.substring(paren));
        }
    }

    private record MethodSelector(String name, String descriptor) {
        static MethodSelector parse(String raw) {
            if (raw == null) {
                return null;
            }
            String selector = raw.trim();
            int descriptorStart = selector.indexOf('(');
            int ownerEnd = selector.indexOf(';');
            // Owner-prefixed selectors are Lpkg/Class;name(...)V. Method names
            // can start with L (LoadTexturePack), so only strip an owner when
            // the first ';' is before the descriptor '('.
            if (selector.startsWith("L") && ownerEnd > 1
                    && (descriptorStart < 0 || ownerEnd < descriptorStart)
                    && selector.substring(1, ownerEnd).contains("/")) {
                selector = selector.substring(ownerEnd + 1);
                descriptorStart = selector.indexOf('(');
            }
            if (descriptorStart <= 0) {
                return null;
            }
            String name = selector.substring(0, descriptorStart);
            String descriptor = selector.substring(descriptorStart);
            if (!name.matches("(?:<init>|<clinit>|[A-Za-z_$][A-Za-z0-9_$]*)")) {
                return null;
            }
            try {
                Type.getMethodType(descriptor);
            } catch (IllegalArgumentException e) {
                return null;
            }
            return new MethodSelector(name, descriptor);
        }
    }
}
