package com.fadedmods.fjl.mixin;

import com.fadedmods.fjl.api.FJLEnvironment;
import com.fadedmods.fjl.api.FJLLogger;
import com.fadedmods.fjl.transform.compat.PluginGameCompatibility;
import org.spongepowered.asm.mixin.transformer.IMixinTransformer;

import java.lang.instrument.Instrumentation;
import java.util.ArrayList;
import java.util.LinkedHashMap;
import java.util.List;
import java.util.Map;
import java.util.concurrent.CopyOnWriteArrayList;

final class FJLMixinRuntime {

    private static final Map<String, MixinConfigValidator.ValidatedConfig> CONFIGS = new LinkedHashMap<>();
    private static final Map<String, List<MixinConfigValidator.ValidatedConfig>> BY_TARGET = new LinkedHashMap<>();
    private static final List<String> RESULTS = new CopyOnWriteArrayList<>();

    private static volatile Instrumentation instrumentation;
    private static volatile FJLLogger logger;
    private static volatile FJLEnvironment environment = FJLEnvironment.UNKNOWN;
    private static volatile IMixinTransformer transformer;
    private static volatile ClassLoader gameClassLoader;
    private static volatile PluginGameCompatibility gameCompatibility;

    private FJLMixinRuntime() {
    }

    static synchronized void configure(
            Instrumentation value,
            FJLLogger log,
            FJLEnvironment side
    ) {
        instrumentation = value;
        logger = log;
        environment = side == null ? FJLEnvironment.UNKNOWN : side;
        gameClassLoader = ClassLoader.getSystemClassLoader();
    }

    static Instrumentation getInstrumentation() {
        Instrumentation value = instrumentation;
        if (value == null) {
            throw new IllegalStateException("FJL Mixin instrumentation is unavailable");
        }
        return value;
    }

    static FJLLogger getLogger() {
        FJLLogger value = logger;
        if (value == null) {
            throw new IllegalStateException("FJL Mixin logger is unavailable");
        }
        return value;
    }

    static FJLEnvironment getEnvironment() {
        return environment;
    }

    static IMixinTransformer getTransformer() {
        return transformer;
    }

    static void setGameCompatibility(PluginGameCompatibility compatibility) {
        gameCompatibility = compatibility;
    }

    static PluginGameCompatibility getGameCompatibility() {
        return gameCompatibility;
    }

    static void setTransformer(IMixinTransformer value) {
        transformer = value;
    }

    static void observeClassLoader(ClassLoader loader) {
        if (loader != null) {
            gameClassLoader = loader;
        }
    }

    static ClassLoader getGameClassLoader() {
        ClassLoader loader = gameClassLoader;
        return loader == null ? ClassLoader.getSystemClassLoader() : loader;
    }

    static synchronized void register(MixinConfigValidator.ValidatedConfig config) {
        MixinConfigValidator.ValidatedConfig existing = CONFIGS.putIfAbsent(config.resource(), config);
        if (existing != null) {
            throw new IllegalArgumentException("Mixin config resource must be globally unique: "
                    + config.resource() + " (plugins " + existing.pluginId() + " and " + config.pluginId() + ")");
        }
        for (String target : config.targetClasses()) {
            BY_TARGET.computeIfAbsent(target, ignored -> new ArrayList<>()).add(config);
        }
    }

    static synchronized void unregister(MixinConfigValidator.ValidatedConfig config) {
        CONFIGS.remove(config.resource(), config);
        for (String target : config.targetClasses()) {
            List<MixinConfigValidator.ValidatedConfig> configs = BY_TARGET.get(target);
            if (configs != null) {
                configs.remove(config);
                if (configs.isEmpty()) {
                    BY_TARGET.remove(target);
                }
            }
        }
    }

    static synchronized boolean isRequiredTarget(String binaryName) {
        List<MixinConfigValidator.ValidatedConfig> configs = BY_TARGET.get(binaryName);
        return configs != null && configs.stream().anyMatch(MixinConfigValidator.ValidatedConfig::failClosed);
    }

    static synchronized String describeTarget(String binaryName) {
        List<MixinConfigValidator.ValidatedConfig> configs = BY_TARGET.get(binaryName);
        if (configs == null || configs.isEmpty()) {
            return "unmapped Mixin target " + binaryName;
        }
        return configs.stream()
                .map(config -> config.pluginId() + "/" + config.resource())
                .distinct()
                .reduce((left, right) -> left + ", " + right)
                .orElse(binaryName);
    }

    static synchronized boolean hasTarget(String binaryName) {
        List<MixinConfigValidator.ValidatedConfig> configs = BY_TARGET.get(binaryName);
        return configs != null && !configs.isEmpty();
    }

    /**
     * Logs and records which Mixins were applied to an installed class override. Mixin marks
     * every member it merges with {@code @MixinMerged(mixin=...)}, so the transformed bytes are
     * the authoritative record of what applied.
     */
    static void recordOverride(String binaryName, byte[] transformed) {
        java.util.Set<String> applied = new java.util.TreeSet<>();
        try {
            org.objectweb.asm.tree.ClassNode node = new org.objectweb.asm.tree.ClassNode();
            new org.objectweb.asm.ClassReader(transformed).accept(node,
                    org.objectweb.asm.ClassReader.SKIP_CODE | org.objectweb.asm.ClassReader.SKIP_FRAMES);
            for (org.objectweb.asm.tree.MethodNode method : node.methods) {
                collectMerged(method.visibleAnnotations, applied);
                collectMerged(method.invisibleAnnotations, applied);
            }
            for (org.objectweb.asm.tree.FieldNode field : node.fields) {
                collectMerged(field.visibleAnnotations, applied);
                collectMerged(field.invisibleAnnotations, applied);
            }
        } catch (Throwable failure) {
            applied.add("<unreadable: " + safeMessage(failure) + ">");
        }
        RESULTS.add("OVERRIDE_MIXINS:" + binaryName + ":" + applied);
        getLogger().info("Applied " + applied.size() + " Mixin(s) to installed class override "
                + binaryName + ": " + applied + " (registered: " + describeTarget(binaryName) + ")");
    }

    private static void collectMerged(List<org.objectweb.asm.tree.AnnotationNode> annotations,
                                      java.util.Set<String> applied) {
        if (annotations == null) {
            return;
        }
        for (org.objectweb.asm.tree.AnnotationNode annotation : annotations) {
            if (!"Lorg/spongepowered/asm/mixin/transformer/meta/MixinMerged;".equals(annotation.desc)
                    || annotation.values == null) {
                continue;
            }
            for (int index = 0; index + 1 < annotation.values.size(); index += 2) {
                if ("mixin".equals(annotation.values.get(index))) {
                    applied.add(String.valueOf(annotation.values.get(index + 1)));
                }
            }
        }
    }

    static void recordSuccess(String binaryName) {
        RESULTS.add("OK:" + binaryName + ":" + describeTarget(binaryName));
    }

    static void recordFailure(String binaryName, Throwable failure) {
        RESULTS.add("FAIL:" + binaryName + ":" + describeTarget(binaryName) + ":"
                + failure.getClass().getName() + ":" + safeMessage(failure));
    }

    static synchronized List<String> getRegisteredConfigNames() {
        return List.copyOf(CONFIGS.keySet());
    }

    static List<String> getResults() {
        return List.copyOf(RESULTS);
    }

    private static String safeMessage(Throwable throwable) {
        String message = throwable.getMessage();
        if (message == null || message.isBlank()) {
            return throwable.getClass().getSimpleName();
        }
        return message.length() <= 1_024 ? message : message.substring(0, 1_024);
    }
}
