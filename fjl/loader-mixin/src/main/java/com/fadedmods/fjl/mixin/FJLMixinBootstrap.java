package com.fadedmods.fjl.mixin;

import com.fadedmods.fjl.api.FJLEnvironment;
import com.fadedmods.fjl.api.FJLCompatibilityException;
import com.fadedmods.fjl.api.FJLGameBuild;
import com.fadedmods.fjl.api.FJLLogger;
import com.fadedmods.fjl.api.PluginManifest;
import com.fadedmods.fjl.transform.StartupPayloadPolicy;
import com.fadedmods.fjl.transform.compat.PluginGameCompatibility;
import org.spongepowered.asm.launch.MixinBootstrap;
import org.spongepowered.asm.mixin.MixinEnvironment;
import org.spongepowered.asm.mixin.Mixins;
import org.spongepowered.asm.mixin.transformer.Config;

import java.io.IOException;
import java.lang.instrument.Instrumentation;
import java.nio.file.Path;
import java.util.ArrayList;
import java.util.List;
import java.util.jar.JarFile;

/** Owns the single Sponge Mixin runtime and transformer used by FJL. */
public final class FJLMixinBootstrap {

    public static final String RUNTIME_VERSION = "0.17.3+mixin.0.8.7";

    private static final List<JarFile> APPENDED_JARS = new ArrayList<>();
    private static boolean initialized;

    private FJLMixinBootstrap() {
    }

    /** Shares the immutable startup selection with all Mixin metadata and bytecode reads. */
    public static synchronized void configurePayloadPolicy(StartupPayloadPolicy policy) {
        if (initialized) {
            throw new IllegalStateException("Payload selection must be configured before Mixin initialization");
        }
        InstalledClassOverrideLookup.configurePayloadPolicy(policy);
    }

    public static synchronized void configureGameCompatibility(PluginGameCompatibility compatibility) {
        if (initialized) {
            throw new IllegalStateException("Game compatibility must be configured before Mixin initialization");
        }
        FJLMixinRuntime.setGameCompatibility(compatibility);
    }

    public static synchronized void initialize(
            Instrumentation instrumentation,
            FJLLogger logger,
            FJLEnvironment environment,
            boolean exportTransformed
    ) {
        if (initialized) {
            return;
        }
        if (instrumentation == null) {
            throw new IllegalStateException("Mixin plugins require Java Instrumentation");
        }
        FJLMixinRuntime.configure(instrumentation, logger, environment);
        System.setProperty("mixin.env.compatLevel", "JAVA_25");
        System.setProperty("mixin.debug.export", Boolean.toString(exportTransformed));
        System.setProperty("mixin.debug.verbose", Boolean.toString(exportTransformed));
        try {
            MixinBootstrap.init();
            if (FJLMixinRuntime.getTransformer() == null) {
                throw new IllegalStateException("Mixin did not offer its transformer to the FJL service");
            }
            instrumentation.addTransformer(new FJLMixinClassFileTransformer(), false);
            initialized = true;
            logger.info("Initialized FJL-owned Sponge Mixin runtime " + RUNTIME_VERSION
                    + " for Java 25 (side=" + environment + ")");
        } catch (Throwable failure) {
            logger.error("Failed to initialize the FJL-owned Mixin runtime", failure);
            throw new IllegalStateException("FJL-owned Mixin runtime initialization failed", failure);
        }
    }

    public static synchronized Registration registerPlugin(
            Path pluginJar,
            PluginManifest manifest,
            FJLEnvironment environment,
            FJLGameBuild gameBuild,
            FJLLogger logger
    ) throws IOException, FJLCompatibilityException {
        return registerPreflight(preflightPlugin(pluginJar, manifest, environment, gameBuild, logger), logger);
    }

    /** Checks every config before appending a JAR or mutating the global Mixin runtime. */
    public static Preflight preflightPlugin(
            Path pluginJar, PluginManifest manifest, FJLEnvironment environment,
            FJLGameBuild gameBuild, FJLLogger logger
    ) throws IOException, FJLCompatibilityException {
        return preflightPlugin(pluginJar, manifest, environment, gameBuild, logger,
                ClassLoader.getSystemClassLoader());
    }

    /** Build tools may supply a resource-only classloader containing the game's compile classpath. */
    public static Preflight preflightPlugin(
            Path pluginJar, PluginManifest manifest, FJLEnvironment environment,
            FJLGameBuild gameBuild, FJLLogger logger, ClassLoader gameClassLoader
    ) throws IOException, FJLCompatibilityException {
        return preflightPlugin(pluginJar, manifest, environment, gameBuild, logger, gameClassLoader, null);
    }

    /** Offline callers may supply their own immutable snapshot without changing runtime selection. */
    public static Preflight preflightPlugin(
            Path pluginJar, PluginManifest manifest, FJLEnvironment environment,
            FJLGameBuild gameBuild, FJLLogger logger, ClassLoader gameClassLoader,
            StartupPayloadPolicy payloadPolicy
    ) throws IOException, FJLCompatibilityException {
        List<String> resources = selectedConfigs(manifest, environment);
        if (resources.isEmpty()) {
            throw new IllegalArgumentException("Transforming plugin " + manifest.getId()
                    + " does not declare a Mixin config for " + environment);
        }

        if (resources.stream().distinct().count() != resources.size()) {
            throw new IllegalArgumentException("Duplicate Mixin config resource in plugin " + manifest.getId());
        }
        MixinConfigValidator validator = new MixinConfigValidator(
                logger, gameBuild, environment, gameClassLoader, payloadPolicy);
        List<MixinConfigValidator.ValidatedConfig> accepted = new ArrayList<>();
        List<String> skipped = new ArrayList<>();
        List<String> variants = new ArrayList<>();
        try (JarFile jar = new JarFile(pluginJar.toFile())) {
            for (String resource : resources) {
                MixinConfigValidator.Validation validation = validator.validate(jar, manifest, resource);
                if (validation.config() != null) {
                    accepted.add(validation.config());
                } else if (validation.notApplicable()) {
                    variants.add(resource + ": " + validation.skipReason());
                } else {
                    skipped.add(resource + ": " + validation.skipReason());
                }
            }
        }
        if (accepted.isEmpty()) {
            if (manifest.isRequired()) {
                throw new IllegalStateException("Required transforming plugin " + manifest.getId()
                        + " has no applicable Mixin configs: " + skipped + variants);
            }
        }
        return new Preflight(pluginJar, manifest.getId(), List.copyOf(accepted), List.copyOf(skipped),
                List.copyOf(variants));
    }

    /** Registers only a completed preflight. Failures here cannot safely be isolated or rolled back. */
    public static synchronized Registration registerPreflight(Preflight preflight, FJLLogger logger)
            throws IOException {
        if (!initialized) {
            throw new IllegalStateException("FJL-owned Mixin runtime is not initialized");
        }
        String pluginId = preflight.pluginId;
        List<MixinConfigValidator.ValidatedConfig> accepted = preflight.accepted;
        List<String> skipped = preflight.skipped;
        List<String> variants = preflight.variants;
        if (accepted.isEmpty()) {
            return new Registration(pluginId, List.of(), skipped, variants);
        }

        JarFile appended = new JarFile(preflight.pluginJar.toFile());
        boolean retained = false;
        try {
            FJLMixinRuntime.getInstrumentation().appendToSystemClassLoaderSearch(appended);
            APPENDED_JARS.add(appended);
            retained = true;
            for (MixinConfigValidator.ValidatedConfig config : accepted) {
                Config parsed = Config.create(config.resource(), MixinEnvironment.getCurrentEnvironment());
                if (parsed == null) {
                    throw new IllegalStateException("Mixin rejected config during pre-registration parse: "
                            + config.resource() + " (plugin=" + pluginId + ")");
                }
            }
            List<String> registered = new ArrayList<>();
            for (MixinConfigValidator.ValidatedConfig config : accepted) {
                FJLMixinRuntime.register(config);
                try {
                    Mixins.addConfiguration(config.resource());
                    boolean visible = Mixins.getConfigs().stream()
                            .anyMatch(candidate -> candidate.getName().equals(config.resource()));
                    if (!visible) {
                        throw new IllegalStateException("Mixin did not retain configuration " + config.resource());
                    }
                    registered.add(config.resource());
                    for (String omitted : config.omittedMixinClasses()) {
                        if (MixinInjectionRecovery.retire(config.resource(), omitted)) {
                            logger.warn("Omitted mixin " + omitted + " from " + config.resource()
                                    + " because its injection point is absent on the class that will load");
                        } else {
                            logger.warn("Could not omit prepared mixin " + config.resource() + ":" + omitted
                                    + "; a later transform will retry without it if that injector fails");
                        }
                    }
                    logger.info("Registered Mixin config " + config.resource() + " from plugin "
                            + pluginId + " targets=" + config.targetClasses());
                } catch (Throwable failure) {
                    FJLMixinRuntime.unregister(config);
                    logger.error("Failed to register Mixin config " + config.resource()
                            + " from plugin " + pluginId, failure);
                    throw new IllegalStateException("Mixin config registration failed for plugin "
                            + pluginId + ": " + config.resource(), failure);
                }
            }
            return new Registration(pluginId, List.copyOf(registered), List.copyOf(skipped), variants);
        } finally {
            if (!retained) {
                appended.close();
            }
        }
    }

    public static synchronized boolean isInitialized() {
        return initialized;
    }

    public static List<String> getRegisteredConfigs() {
        return FJLMixinRuntime.getRegisteredConfigNames();
    }

    public static List<String> getTransformationResults() {
        return FJLMixinRuntime.getResults();
    }

    private static List<String> selectedConfigs(PluginManifest manifest, FJLEnvironment environment) {
        List<String> configs = new ArrayList<>(manifest.getMixinConfigs("common"));
        if (environment == FJLEnvironment.CLIENT) {
            configs.addAll(manifest.getMixinConfigs("client"));
        } else if (environment == FJLEnvironment.SERVER) {
            configs.addAll(manifest.getMixinConfigs("server"));
        }
        return List.copyOf(configs);
    }

    public record Registration(String pluginId, List<String> registeredConfigs, List<String> skippedConfigs,
                               List<String> notApplicableConfigs) {
        public Registration(String pluginId, List<String> registeredConfigs, List<String> skippedConfigs) {
            this(pluginId, registeredConfigs, skippedConfigs, List.of());
        }
    }

    public static final class Preflight {
        private final Path pluginJar;
        private final String pluginId;
        private final List<MixinConfigValidator.ValidatedConfig> accepted;
        private final List<String> skipped;
        private final List<String> variants;

        private Preflight(Path pluginJar, String pluginId,
                          List<MixinConfigValidator.ValidatedConfig> accepted, List<String> skipped,
                          List<String> variants) {
            this.pluginJar = pluginJar;
            this.pluginId = pluginId;
            this.accepted = accepted;
            this.skipped = skipped;
            this.variants = variants;
        }

        public List<String> configResources() {
            return accepted.stream().map(MixinConfigValidator.ValidatedConfig::resource).toList();
        }

        public List<String> skippedConfigs() {
            return skipped;
        }

        /** Optional configs that declared other game builds via fjlBuilds and did not apply here. */
        public List<String> notApplicableConfigs() {
            return variants;
        }
    }
}
