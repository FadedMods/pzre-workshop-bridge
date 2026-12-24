package com.fadedmods.fjl.core;

import com.fadedmods.fjl.api.FJLEnvironment;
import com.fadedmods.fjl.api.FJLGameBuild;
import com.fadedmods.fjl.api.FJLPlugin;
import com.fadedmods.fjl.api.FJLVersion;
import com.fadedmods.fjl.api.LifecyclePhase;
import com.fadedmods.fjl.api.LoaderConstants;
import com.fadedmods.fjl.api.PluginEnvironment;
import com.fadedmods.fjl.api.PluginState;
import com.fadedmods.fjl.api.event.LifecycleEvent;
import com.fadedmods.fjl.api.event.PluginStateEvent;
import com.fadedmods.fjl.api.game.FJLGameCompatibility;
import com.fadedmods.fjl.core.classloading.PluginClassLoader;
import com.fadedmods.fjl.core.bridge.LuaBridgeFacade;
import com.fadedmods.fjl.core.compat.GameHookPreflight;
import com.fadedmods.fjl.core.compat.PzGameCompatibility;
import com.fadedmods.fjl.core.compat.zombiebuddy.ZombieBuddyRuntime;
import com.fadedmods.fjl.core.config.LoaderBootstrapConfig;
import com.fadedmods.fjl.core.config.PropertiesConfig;
import com.fadedmods.fjl.core.diagnostics.DiagnosticsWriter;
import com.fadedmods.fjl.core.diagnostics.NativeCrashDiagnostics;
import com.fadedmods.fjl.core.discovery.DiscoveredPlugin;
import com.fadedmods.fjl.core.discovery.PluginDiscovery;
import com.fadedmods.fjl.core.enabled.EnabledModResolver;
import com.fadedmods.fjl.core.env.EnvironmentDetector;
import com.fadedmods.fjl.core.event.EventBusImpl;
import com.fadedmods.fjl.core.log.FJLLoggerImpl;
import com.fadedmods.fjl.core.path.FJLPathsImpl;
import com.fadedmods.fjl.core.plugin.PluginContainerImpl;
import com.fadedmods.fjl.core.plugin.PluginContextImpl;
import com.fadedmods.fjl.core.plugin.PluginManagerImpl;
import com.fadedmods.fjl.core.resolve.DependencyResolver;
import com.fadedmods.fjl.core.server.ServerManifestSync;
import com.fadedmods.fjl.core.service.ServiceRegistry;
import com.fadedmods.fjl.mixin.FJLMixinBootstrap;
import com.fadedmods.fjl.transform.TransformEngine;
import com.fadedmods.fjl.transform.InstalledClassOverrideStage;
import com.fadedmods.fjl.transform.StartupPayloadPolicy;
import com.fadedmods.fjl.transform.compat.GameCompatibilityPlan;
import com.fadedmods.fjl.transform.compat.PluginGameCompatibility;

import java.io.IOException;
import java.lang.instrument.Instrumentation;
import java.nio.file.Files;
import java.nio.file.Path;
import java.time.Instant;
import java.time.ZoneOffset;
import java.time.format.DateTimeFormatter;
import java.util.ArrayList;
import java.util.HashSet;
import java.util.LinkedHashMap;
import java.util.List;
import java.util.Map;
import java.util.Optional;
import java.util.Set;
import java.util.stream.Collectors;
import java.util.concurrent.atomic.AtomicBoolean;

/**
 * Central loader runtime started from the Java agent premain.
 */
public final class LoaderEngine {

    private static final AtomicBoolean STARTED = new AtomicBoolean(false);
    private static volatile LoaderEngine INSTANCE;

    private final Instrumentation instrumentation;
    private final LoaderBootstrapConfig config;
    private final FJLVersion loaderVersion = FJLVersion.parse(LoaderConstants.VERSION);

    private FJLLoggerImpl logger;
    private FJLPathsImpl paths;
    private FJLEnvironment environment;
    private FJLGameBuild gameBuild;
    private EventBusImpl eventBus;
    private ServiceRegistry services;
    private PluginManagerImpl pluginManager;
    private TransformEngine transformEngine;
    private StartupPayloadPolicy startupPayloadPolicy;
    private List<GameHookPreflight.Check> gameHookChecks = List.of();
    private String compatibilityFallback;
    private ZombieBuddyRuntime zombieBuddyRuntime;
    private com.fadedmods.fjl.core.runtime.RuntimeServices runtimeServices;
    private com.fadedmods.fjl.core.runtime.NativeIntegrationBridgeService nativeIntegrationBridge;

    public com.fadedmods.fjl.core.runtime.RuntimeServices getRuntimeIfCreated() { return runtimeServices; }
    public com.fadedmods.fjl.api.FJLPaths getPaths() { return paths; }

    public Optional<FJLGameCompatibility> getGameCompatibility() {
        return services == null ? Optional.empty() : services.get(FJLGameCompatibility.class);
    }

    public com.fadedmods.fjl.core.runtime.RuntimeServices getRuntimeServices() {
        return (com.fadedmods.fjl.core.runtime.RuntimeServices) services
                .get(com.fadedmods.fjl.api.runtime.FJLRuntime.class).orElseThrow();
    }
    private LifecyclePhase phase = LifecyclePhase.AGENT_START;
    private final List<PluginContainerImpl> loadOrder = new ArrayList<>();
    private String failureCause;

    public LoaderEngine(Instrumentation instrumentation, LoaderBootstrapConfig config) {
        this.instrumentation = instrumentation;
        this.config = config;
    }

    public static LoaderEngine getInstance() {
        return INSTANCE;
    }

    public static boolean isStarted() {
        return STARTED.get();
    }

    public static boolean start(Instrumentation instrumentation, String agentArgs) {
        if (!STARTED.compareAndSet(false, true)) {
            System.err.println("[FJL] LoaderEngine.start called more than once; ignoring");
            return INSTANCE != null && INSTANCE.failureCause == null;
        }
        LoaderBootstrapConfig config;
        try {
            config = LoaderBootstrapConfig.resolve(agentArgs);
        } catch (Throwable t) {
            System.err.println("[FJL] Failed to resolve bootstrap configuration; loader is disabled");
            t.printStackTrace(System.err);
            return false;
        }
        LoaderEngine engine = new LoaderEngine(instrumentation, config);
        INSTANCE = engine;
        try {
            engine.bootstrap();
        } catch (Throwable t) {
            engine.failureCause = t.toString();
            if (engine.logger != null) {
                engine.logger.error("FJL bootstrap failed", t);
                engine.writeCrash(t);
            } else {
                System.err.println("[FJL] Bootstrap failed before logger init: " + t);
                t.printStackTrace(System.err);
            }
            // Do not rethrow: allow the host application to continue when possible
            return false;
        }
        return true;
    }

    private void bootstrap() throws Exception {
        String diagnosticScope = Boolean.getBoolean("fjl.coopServer") ? "coop-server" : null;
        paths = new FJLPathsImpl(config.getGameRoot(), config.getZomboidHome(), diagnosticScope);
        paths.ensureDirectories();
        Path logFile = paths.getLogsDir().resolve("fjl-latest.log");
        logger = new FJLLoggerImpl("FJL", logFile, config.isDebug());
        logger.info("============================================================");
        logger.info(LoaderConstants.PRODUCT_NAME + " v" + loaderVersion + " starting");
        logger.info("Java " + System.getProperty("java.version") + " / " + System.getProperty("os.name"));
        var nativeCrash = NativeCrashDiagnostics.capture();
        logger.info("JVM PID " + nativeCrash.pid() + ", fatal-error report paths: " + nativeCrash.errorFileCandidates());
        logger.info("Game root: " + paths.getGameRoot());
        logger.info("Zomboid home: " + paths.getZomboidHome());
        logger.info("Safe mode: " + config.isSafeMode());
        logger.info("Debug: " + config.isDebug());
        logger.info("Profile: " + config.getProfile());

        // Snapshot ownership as data and install selection before build detection, discovery,
        // safe-mode return or any third-party compatibility/preload/entrypoint code.
        System.setProperty("fjl.game.root", paths.getGameRoot().toAbsolutePath().normalize().toString());
        startupPayloadPolicy = StartupPayloadPolicy.create(
                paths.getGameRoot(), config.isStalePayloadGuard(), logger);
        FJLMixinBootstrap.configurePayloadPolicy(startupPayloadPolicy);
        InstalledClassOverrideStage installedOverrides = new InstalledClassOverrideStage(
                logger, paths.getGameRoot(), startupPayloadPolicy);
        if (instrumentation != null) {
            instrumentation.addTransformer(installedOverrides, false);
        }

        eventBus = new EventBusImpl(logger);
        services = new ServiceRegistry();
        pluginManager = new PluginManagerImpl();

        setPhase(LifecyclePhase.AGENT_START);

        EnvironmentDetector detector = new EnvironmentDetector(logger);
        environment = detector.detectEnvironment();
        gameBuild = detector.detectGameBuild(paths.getGameRoot(), paths.getZomboidHome());
        logger.info("Environment: " + environment + ", PZ build: " + gameBuild);
        transformEngine = new TransformEngine(logger, gameBuild, config.isExportTransformed(),
                paths.getLoaderHome(), paths.getGameRoot(), installedOverrides);
        var gameJar = StartupPayloadPolicy.locateGameJar(paths.getGameRoot());
        gameJar.ifPresent(jar -> {
            gameHookChecks = GameHookPreflight.inspect(jar, transformEngine.getCompatibilityRegistry(),
                    environment, installedOverrides, logger);
            gameHookChecks.stream().filter(check -> check.required() && !check.compatible()).findFirst()
                    .ifPresent(check -> {
                        compatibilityFallback = check.hook() + " — " + check.detail();
                        logger.warn("Entering compatibility safe mode for " + gameBuild + ": " + compatibilityFallback);
                    });
        });
        GameCompatibilityPlan gameCompatibility = isSafeMode() ? GameCompatibilityPlan.EMPTY
                : GameCompatibilityPlan.inspect(gameJar.orElse(null), installedOverrides, logger);
        if (!isSafeMode()) {
            var gameApi = new PzGameCompatibility(gameCompatibility, ClassLoader.getSystemClassLoader(), environment);
            services.register(FJLGameCompatibility.class, gameApi);
            logger.info("Game compatibility capabilities: " + gameApi.getCapabilities().stream().sorted().toList());
            if (!gameCompatibility.legacy().isEmpty()) {
                logger.info("Verified legacy game call adapters: " + gameCompatibility.legacy().symbols());
            }
        }

        if (environment == FJLEnvironment.CLIENT && !isSafeMode()
                && Boolean.getBoolean("fjl.nativeIntegrationBridge")) {
            services.registerLazy(com.fadedmods.fjl.api.runtime.FJLNativeIntegrationBridge.class, () -> {
                nativeIntegrationBridge = new com.fadedmods.fjl.core.runtime.NativeIntegrationBridgeService();
                return nativeIntegrationBridge;
            });
        }
        if (!isSafeMode()) services.registerLazy(com.fadedmods.fjl.api.runtime.FJLRuntime.class, () -> {
            var runtime = new com.fadedmods.fjl.core.runtime.RuntimeServices(logger,paths.getLoaderHome(),environment==FJLEnvironment.SERVER);
            runtimeServices=runtime;
            try { com.fadedmods.fjl.core.bridge.RuntimeLuaBridge.attachIfReady(runtime,logger); }
            catch(RuntimeException failure) { runtime.close(); runtimeServices=null; throw failure; }
            return runtime;
        });
        if (compatibilityFallback == null) {
            ServerManifestSync.runIfConfigured(logger, paths, config, environment);
        }
        if (instrumentation == null) {
            logger.warn("No Instrumentation available — transformers will not run");
        } else if (compatibilityFallback == null) {
            // Installed loose class overrides are selected first, by a retransformation-incapable
            // stage registered before Mixin. Incapable transformers run before capable ones and in
            // registration order, so Mixins and the compat hooks below transform the override.
            instrumentation.addTransformer(transformEngine, true);
            if (!isSafeMode()) {
                instrumentation.addTransformer(
                        new com.fadedmods.fjl.core.compat.LuaReloadCompatibilityTransformer(logger), true);
                instrumentation.addTransformer(
                        new com.fadedmods.fjl.core.compat.OptionalAnimationDirectoriesTransformer(logger), true);
            }
            if (environment == FJLEnvironment.CLIENT) {
                Path agentPath = Path.of(LoaderEngine.class.getProtectionDomain().getCodeSource().getLocation().toURI());
                com.fadedmods.fjl.core.server.CoopServerLaunch.configure(config, agentPath, logger);
                instrumentation.addTransformer(new com.fadedmods.fjl.core.server.CoopServerLaunchTransformer(logger), false);
            }
            if (environment == FJLEnvironment.CLIENT && !isSafeMode()) {
                instrumentation.addTransformer(
                        new com.fadedmods.fjl.core.enabled.SelectionGuardTransformer(logger), false);
                instrumentation.addTransformer(
                        new com.fadedmods.fjl.core.enabled.WorldSelectionGuardTransformer(logger), false);
            }
            logger.info("Registered ClassFileTransformer");
        }

        setPhase(LifecyclePhase.DISCOVERY);
        PluginDiscovery discovery = new PluginDiscovery(logger, gameBuild.getVersion(), gameCompatibility.supportsRenamedModIds());
        List<DiscoveredPlugin> discovered = discovery.discover(
                paths.getModsDir(),
                paths.getStandalonePluginsDir(),
                config.getExtraPluginDirs(),
                paths.getGameRoot(),
                config.getWorkshopDirs()
        );
        logger.info("Discovered " + discovered.size() + " plugin JAR(s)");

        if (isSafeMode()) {
            logger.warn("SAFE MODE active — third-party plugins will not be loaded");
            for (DiscoveredPlugin d : discovered) {
                PluginContainerImpl c = new PluginContainerImpl(d);
                c.setState(PluginState.SKIPPED);
                c.setEnabledFlag(false);
                c.setSkipReason(compatibilityFallback == null ? "safe-mode" : "compatibility-safe-mode: " + compatibilityFallback);
                pluginManager.add(c);
                logger.info("Skipped plugin " + d.getId() + " (safe mode)");
            }
            LuaBridgeFacade.INSTANCE.configure(environment, List.copyOf(pluginManager.getInternalAll()));
            writeDiagnostics();
            Runtime.getRuntime().addShutdownHook(new Thread(this::shutdown, "fjl-shutdown"));
            return;
        }

        zombieBuddyRuntime = new ZombieBuddyRuntime(instrumentation, logger, paths.getLoaderHome(),
                gameCompatibility.legacy(), discovery.getModIdAliases());
        zombieBuddyRuntime.installHooks(discovered);

        EnabledModResolver enabledResolver = new EnabledModResolver(
                logger,
                paths.getProfilesDir(),
                paths.getZomboidHome(),
                config.getProfile(),
                config.getServerName(),
                environment,
                discovery::getModIdAliases
        );
        Map<String, EnabledModResolver.Decision> enableMap = enabledResolver.resolve(discovered);

        if (environment == FJLEnvironment.CLIENT && zombieBuddyRuntime.isProvider()) {
            // A menu candidate may satisfy the provider requirement before selection, but
            // this policy check never changes the actual startup Java selection above.
            Set<String> menuOwners = new HashSet<>();
            for (DiscoveredPlugin candidate : discovered)
                menuOwners.addAll(enabledResolver.resolveOwningModIds(candidate));
            Map<String, EnabledModResolver.Decision> menuPolicy =
                    enabledResolver.resolveForMods(discovered, menuOwners);
            Set<String> permitted = new HashSet<>();
            for (DiscoveredPlugin candidate : discovered) {
                if (!candidate.isZombieBuddy() || !menuPolicy.get(candidate.getId()).enabled()
                        || !environment.allows(candidate.getManifest().getEnvironment())
                        || gameBuild.getVersion().equals("0.0.0")
                        || !candidate.getManifest().supportsBuild(gameBuild)
                        || candidate.getZombieBuddyMetadata().gameVersionRefusal(gameBuild.getVersion()) != null)
                    continue;
                permitted.add(candidate.getId());
            }
            zombieBuddyRuntime.configureMenuEligibility(permitted);
        }

        List<DiscoveredPlugin> enabled = new ArrayList<>();
        for (DiscoveredPlugin d : discovered) {
            PluginContainerImpl c = new PluginContainerImpl(d);
            pluginManager.add(c);
            EnabledModResolver.Decision decision = enableMap.getOrDefault(
                    d.getId(), new EnabledModResolver.Decision(false, "no-decision"));
            if (!decision.enabled()) {
                c.setState(PluginState.SKIPPED);
                c.setEnabledFlag(false);
                c.setSkipReason(decision.source());
                continue;
            }
            if (d.isZombieBuddy() && !zombieBuddyRuntime.isProvider()) {
                refusePlugin(c, zombieBuddyRuntime.getYieldReason(), null);
                continue;
            }
            if (!environment.allows(d.getManifest().getEnvironment())) {
                c.setState(PluginState.SKIPPED);
                c.setEnabledFlag(false);
                c.setSkipReason("environment-mismatch:" + environment + "/" + d.getManifest().getEnvironment());
                logger.info("Skipping " + d.getId() + " due to environment mismatch");
                continue;
            }
            boolean buildUnknown = gameBuild.getVersion().equals("0.0.0");
            if (buildUnknown && (d.getManifest().isTransforming()
                    || !d.getManifest().getSupportedPZBuilds().isEmpty())) {
                String msg = "Cannot validate plugin " + d.getId()
                        + " because the Project Zomboid build could not be detected";
                refusePlugin(c, msg, null);
                continue;
            }
            if (!buildUnknown && !d.getManifest().supportsBuild(gameBuild)) {
                String msg = "Plugin " + d.getId() + " does not support PZ build " + gameBuild
                        + " (supported: " + d.getManifest().getSupportedPZBuilds() + ")";
                refusePlugin(c, msg, null);
                continue;
            }
            if (d.isZombieBuddy()) {
                String reason = d.getZombieBuddyMetadata().gameVersionRefusal(gameBuild.getVersion());
                if (reason != null) { refusePlugin(c, reason, null); continue; }
            }
            // Entrypoint side sanity
            if (!d.isZombieBuddy() && !hasUsableEntrypoint(d, environment)) {
                String msg = "Plugin " + d.getId() + " has no usable entrypoints for " + environment;
                refusePlugin(c, msg, null);
                continue;
            }
            enabled.add(d);
        }

        // Complete admission checks for all plugins before any third-party transform is registered.
        // A rejected required config never enters Mixin; accepted required configs still fail closed.
        Map<String, FJLMixinBootstrap.Preflight> preflights = new LinkedHashMap<>();
        Map<String, String> configOwners = new LinkedHashMap<>();
        List<DiscoveredPlugin> admitted = new ArrayList<>();
        Map<String, String> compatibilityRefusals = zombieBuddyRuntime.validateSelected(enabled);
        for (DiscoveredPlugin d : enabled) {
            try {
                if (d.isZombieBuddy()) {
                    String reason = compatibilityRefusals.get(d.getId());
                    if (reason != null) throw new IllegalArgumentException(reason);
                } else if (d.getManifest().isTransforming()) {
                    FJLMixinBootstrap.Preflight preflight = FJLMixinBootstrap.preflightPlugin(
                            d.getJarPath(), d.getManifest(), environment, gameBuild, logger.getChild(d.getId()));
                    for (String resource : preflight.configResources()) {
                        String owner = configOwners.putIfAbsent(resource, d.getId());
                        if (owner != null) {
                            String reason = "Mixin config resource " + resource
                                    + " is shared by plugins " + owner + " and " + d.getId();
                            refusePlugin(pluginManager.getInternal(owner), reason, null);
                            throw new IllegalArgumentException(reason);
                        }
                    }
                    preflights.put(d.getId(), preflight);
                }
                admitted.add(d);
            } catch (Exception | LinkageError e) {
                refusePlugin(pluginManager.getInternal(d.getId()), "preflight: " + e.getMessage(), e);
            }
        }
        admitted.removeIf(d -> pluginManager.getInternal(d.getId()).getState() == PluginState.FAILED);

        // Classpath conflicts are reversible admission failures. Detect them across
        // the whole compatibility set before any third-party registration starts.
        for (var refusal : zombieBuddyRuntime.preparationRefusals(admitted).entrySet()) {
            refusePlugin(pluginManager.getInternal(refusal.getKey()), "preflight: " + refusal.getValue(), null);
        }
        admitted.removeIf(d -> pluginManager.getInternal(d.getId()).getState() == PluginState.FAILED);

        setPhase(LifecyclePhase.DEPENDENCY_RESOLUTION);
        DependencyResolver resolver = new DependencyResolver(logger, loaderVersion);
        DependencyResolver.Result resolved = resolver.resolve(admitted);
        Set<String> resolvedIds = resolved.getLoadOrder().stream()
                .map(DiscoveredPlugin::getId)
                .collect(Collectors.toSet());
        for (DiscoveredPlugin plugin : admitted) {
            if (!resolvedIds.contains(plugin.getId())) {
                PluginContainerImpl container = pluginManager.getInternal(plugin.getId());
                refusePlugin(container, resolved.getRefusals().getOrDefault(
                        plugin.getId(), "dependency-resolution"), null);
            }
        }
        if (resolved.hasHardErrors()) {
            logger.warn("Refused plugins with dependency errors; continuing with "
                    + resolved.getLoadOrder().size() + " independent plugin(s)");
        }

        setPhase(LifecyclePhase.TRANSFORM_REGISTRATION);
        if (instrumentation != null && !gameCompatibility.legacy().isEmpty()) {
            var nativeJars = resolved.getLoadOrder().stream().filter(plugin -> !plugin.isZombieBuddy())
                    .map(DiscoveredPlugin::getJarPath).toList();
            if (!nativeJars.isEmpty()) {
                var legacy = new PluginGameCompatibility(gameCompatibility.legacy(), nativeJars, logger);
                instrumentation.addTransformer(legacy, false);
                FJLMixinBootstrap.configureGameCompatibility(legacy);
            }
        }
        List<DiscoveredPlugin> transformingPlugins = resolved.getLoadOrder().stream()
                .filter(plugin -> plugin.getManifest().isTransforming() && !plugin.isZombieBuddy())
                .toList();
        if (!transformingPlugins.isEmpty()) {
            try {
                FJLMixinBootstrap.initialize(
                        instrumentation, logger, environment, config.isExportTransformed());
            } catch (RuntimeException e) {
                failureCause = "Failed to initialize Mixin runtime: " + e;
                writeDiagnostics();
                throw e;
            }
        }
        for (DiscoveredPlugin d : resolved.getLoadOrder()) {
            if (d.isZombieBuddy()) continue;
            if (d.getManifest().isTransforming()) {
                PluginContainerImpl container = pluginManager.getInternal(d.getId());
                try {
                    FJLMixinBootstrap.Registration registration = FJLMixinBootstrap.registerPreflight(
                            preflights.get(d.getId()), logger.getChild(d.getId()));
                    for (String skipped : registration.skippedConfigs()) {
                        logger.warn("Optional Mixin config skipped for " + d.getId() + ": " + skipped);
                    }
                    for (String variant : registration.notApplicableConfigs()) {
                        logger.info("Optional Mixin variant for another game build left inactive for "
                                + d.getId() + ": " + variant);
                    }
                    if (registration.registeredConfigs().isEmpty()) {
                        logger.warn("Transforming plugin " + d.getId()
                                + " has no applicable Mixin configs on " + environment);
                    }
                } catch (Exception | LinkageError e) {
                    String msg = "Mixin registration failed for plugin " + d.getId() + ": " + e.getMessage();
                    failureCause = msg;
                    container.setState(PluginState.FAILED);
                    container.setSkipReason(msg);
                    logger.error(msg, e);
                    writeDiagnostics();
                    throw e;
                }
            }
            transformEngine.registerPlugin(d.getManifest());
        }
        // Native Mixin configs and the complete compatibility registry are ready before
        // retransformation can define target/helper classes. Installed overrides still run first.
        writeDiagnostics();
        for (var refusal : zombieBuddyRuntime.prepareSelected(resolved.getLoadOrder()).entrySet())
            refusePlugin(pluginManager.getInternal(refusal.getKey()), "preflight: " + refusal.getValue(), null);
        for (DiscoveredPlugin d : resolved.getLoadOrder())
            if (d.isZombieBuddy() && pluginManager.getInternal(d.getId()).getState() != PluginState.FAILED)
                transformEngine.registerPlugin(d.getManifest());

        setPhase(LifecyclePhase.PLUGIN_LOAD);
        for(var failed:zombieBuddyRuntime.startPreloads().entrySet()) {
            markPluginRuntimeFailed(failed.getKey(),failed.getValue());
        }
        ClassLoader parent = LoaderEngine.class.getClassLoader();
        for (DiscoveredPlugin d : resolved.getLoadOrder()) {
            PluginContainerImpl container = pluginManager.getInternal(d.getId());
            if(container.getState()==PluginState.FAILED) continue;
            try {
                if (d.isZombieBuddy()) {
                    setPluginState(container, PluginState.LOADED);
                    loadOrder.add(container);
                    logger.info("Prepared ZombieBuddy plugin " + d.getId()
                            + " for active-mod initialization");
                    continue;
                }
                PluginClassLoader cl = new PluginClassLoader(
                        d.getId(), d.getJarPath(), parent, d.getManifest().isTransforming());
                // Wire dependency classloaders
                for (String depId : d.getManifest().getDepends().keySet()) {
                    if (LoaderConstants.FJL_DEPENDENCY_ID.equals(depId)) {
                        continue;
                    }
                    PluginContainerImpl dep = pluginManager.getInternal(depId);
                    if (dep == null || dep.getState() != PluginState.LOADED
                            || !(dep.getClassLoader() instanceof PluginClassLoader pcl)) {
                        throw new IllegalStateException("Plugin " + d.getId()
                                + " dependency " + depId + " did not load successfully");
                    }
                    cl.addDependency(pcl);
                }
                container.setClassLoader(cl);
                container.setState(PluginState.RESOLVED);

                List<String> entryClasses = resolveEntrypoints(d, environment);
                for (String className : entryClasses) {
                    Class<?> clazz = Class.forName(className, true, cl);
                    if (!FJLPlugin.class.isAssignableFrom(clazz)) {
                        throw new IllegalStateException(className + " does not implement FJLPlugin");
                    }
                    FJLPlugin plugin = (FJLPlugin) clazz.getDeclaredConstructor().newInstance();
                    PropertiesConfig pluginConfig = new PropertiesConfig(
                            paths.getPluginDataDir(d.getId()).resolve("config.properties"),
                            logger.getChild(d.getId())
                    );
                    Files.createDirectories(paths.getPluginDataDir(d.getId()));
                    PluginContextImpl ctx = new PluginContextImpl(
                            container,
                            pluginManager,
                            environment,
                            logger.getChild(d.getId()),
                            eventBus,
                            paths,
                            pluginConfig,
                            services,
                            loaderVersion,
                            gameBuild,
                            false,
                            config.isDebug()
                    );
                    plugin.onLoad(ctx);
                    container.addInstance(plugin);
                }
                setPluginState(container, PluginState.LOADED);
                loadOrder.add(container);
                logger.info("Loaded plugin " + d.getId() + " v" + d.getManifest().getVersion());
            } catch (Exception | LinkageError e) {
                cleanupFailedLoad(container);
                String reason = loadFailureReason(d, e);
                container.setState(PluginState.FAILED);
                container.setSkipReason(reason);
                logger.error("Failed to load plugin " + d.getId() + ": " + reason, e);
                if (d.getManifest().isRequired()) {
                    failureCause = "Required plugin failed: " + d.getId() + " — " + e;
                    writeDiagnostics();
                    throw e;
                }
            }
        }

        Throwable requiredEnableFailure = null;
        for (PluginContainerImpl c : loadOrder) {
            try {
                if (!c.getInstances().isEmpty()) {
                    for (FJLPlugin plugin : c.getInstances()) {
                        plugin.onEnable();
                    }
                    setPluginState(c, PluginState.ENABLED);
                }
            } catch (Exception | LinkageError e) {
                String reason = enableFailureReason(c, e);
                c.setSkipReason(reason);
                logger.error("onEnable failed for " + c.getId() + ": " + reason, e);
                setPluginState(c, PluginState.FAILED);
                // A required plugin still fails closed, but only after the selection session
                // exists. Aborting here left resolver null and the client reported
                // "FJL cannot verify Java selection" for every server.
                if (c.isRequired() && requiredEnableFailure == null) {
                    requiredEnableFailure = e;
                }
            }
        }

        LuaBridgeFacade.INSTANCE.configure(environment, List.copyOf(pluginManager.getInternalAll()));
        com.fadedmods.fjl.core.enabled.PluginSelectionSession.INSTANCE.configure(
                enabledResolver, () -> discovery.discover(paths.getModsDir(), paths.getStandalonePluginsDir(),
                        config.getExtraPluginDirs(), paths.getGameRoot(), config.getWorkshopDirs()),
                pluginManager.getInternalAll(), paths.getZomboidHome(), environment, discovery::getRefusals,
                zombieBuddyRuntime.isProvider());
        setPhase(LifecyclePhase.GAME_BOOTSTRAP);
        writeDiagnostics();
        Runtime.getRuntime().addShutdownHook(new Thread(this::shutdown, "fjl-shutdown"));
        if (requiredEnableFailure != null) {
            failureCause = "Required plugin failed during enable";
            if (requiredEnableFailure instanceof Error error) {
                throw error;
            }
            throw new IllegalStateException(requiredEnableFailure);
        }
        logger.info("FJL bootstrap complete — " + loadOrder.size() + " plugin(s) enabled");
    }

    private boolean hasUsableEntrypoint(DiscoveredPlugin d, FJLEnvironment env) {
        List<String> common = d.getManifest().getEntrypoints("common");
        if (!common.isEmpty()) {
            return true;
        }
        if (env == FJLEnvironment.CLIENT) {
            if (!d.getManifest().getEntrypoints("client").isEmpty()) {
                return true;
            }
        }
        if (env == FJLEnvironment.SERVER) {
            if (!d.getManifest().getEntrypoints("server").isEmpty()) {
                return true;
            }
        }
        // SERVER plugin on client without common is invalid
        if (d.getManifest().getEnvironment() == PluginEnvironment.SERVER && env == FJLEnvironment.CLIENT) {
            return false;
        }
        if (d.getManifest().getEnvironment() == PluginEnvironment.CLIENT && env == FJLEnvironment.SERVER) {
            // client-only entrypoints on server: only if common/server empty → reject
            return !d.getManifest().getEntrypoints("server").isEmpty();
        }
        return false;
    }

    /**
     * A LinkageError while loading a plugin means its JAR is damaged or built for another
     * runtime, not that FJL or the game is broken. Name the file so the player knows which
     * mod to re-download instead of reading a bare "Truncated class file" stack.
     */
    private static String enableFailureReason(PluginContainerImpl plugin, Throwable failure) {
        if (failure instanceof ClassFormatError) {
            return "A Mixin failed while defining a game class (" + failure.getMessage()
                    + "). See fjl-latest.log.";
        }
        String detail = loadFailureReason(plugin.getDiscovered(), failure);
        detail = detail.replaceAll("[\\r\\n\\t]+", " ").trim();
        return detail.length() <= 900 ? detail : detail.substring(0, 900) + "... (see fjl-latest.log)";
    }

    private static String loadFailureReason(DiscoveredPlugin plugin, Throwable failure) {
        if (failure instanceof LinkageError) {
            return "Damaged or incompatible plugin JAR " + plugin.getJarPath().getFileName()
                    + " (" + failure + "). Re-download or disable this mod.";
        }
        return failure.toString();
    }

    private void refusePlugin(PluginContainerImpl container, String reason, Throwable cause) {
        container.setState(PluginState.FAILED);
        container.setEnabledFlag(false);
        container.setSkipReason(reason);
        if (zombieBuddyRuntime != null) zombieBuddyRuntime.refuse(container.getDiscovered(), reason);
        String message = "Refused plugin " + container.getId() + " (" + container.getName() + "): " + reason;
        if (cause == null) {
            logger.error(message);
        } else {
            logger.error(message, cause);
        }
    }

    private List<String> resolveEntrypoints(DiscoveredPlugin d, FJLEnvironment env) {
        List<String> result = new ArrayList<>(d.getManifest().getEntrypoints("common"));
        if (env == FJLEnvironment.CLIENT) {
            result.addAll(d.getManifest().getEntrypoints("client"));
        }
        if (env == FJLEnvironment.SERVER) {
            result.addAll(d.getManifest().getEntrypoints("server"));
        }
        return result;
    }

    /**
     * Called by bootstrap hooks / bridge when the game is ready.
     */
    public void notifyGameReady() {
        if (phase == LifecyclePhase.GAME_READY || phase == LifecyclePhase.SHUTDOWN) {
            return;
        }
        try {
            setPhase(LifecyclePhase.GAME_READY);
            for (PluginContainerImpl c : loadOrder) {
                if (c.getState() != PluginState.ENABLED && c.getState() != PluginState.LOADED) {
                    continue;
                }
                String failedDependency = c.getManifest().getDepends().keySet().stream()
                        .filter(id -> pluginManager.getInternal(id) != null
                                && pluginManager.getInternal(id).getState() == PluginState.FAILED)
                        .findFirst().orElse(null);
                if (failedDependency != null) {
                    refusePlugin(c, "Game-ready dependency failed: " + failedDependency, null);
                    continue;
                }
                try {
                    if (!c.getInstances().isEmpty()) {
                        for (FJLPlugin plugin : c.getInstances()) {
                            plugin.onGameReady();
                        }
                        setPluginState(c, PluginState.GAME_READY);
                    }
                } catch (Exception e) {
                    refusePlugin(c, "onGameReady failed: " + e.getMessage(), e);
                }
            }
            logger.info("All plugins notified: GAME_READY");
            writeDiagnostics();
        } catch (Exception e) {
            logger.error("notifyGameReady failed", e);
        }
    }

    private void shutdown() {
        try {
            setPhase(LifecyclePhase.SHUTDOWN);
            if (runtimeServices!=null) runtimeServices.close();
            if (nativeIntegrationBridge != null) nativeIntegrationBridge.close();
            for (int i = loadOrder.size() - 1; i >= 0; i--) {
                PluginContainerImpl c = loadOrder.get(i);
                try {
                    if (!c.getInstances().isEmpty()) {
                        List<FJLPlugin> instances = c.getInstances();
                        for (int j = instances.size() - 1; j >= 0; j--) {
                            instances.get(j).onDisable();
                            instances.get(j).onShutdown();
                        }
                    }
                    setPluginState(c, PluginState.DISABLED);
                    if (c.getClassLoader() instanceof PluginClassLoader pcl) {
                        try {
                            pcl.close();
                        } catch (IOException e) {
                            logger.warn("Failed closing classloader for " + c.getId(), e);
                        }
                    }
                } catch (Exception e) {
                    logger.error("Shutdown failed for " + c.getId(), e);
                }
            }
            writeDiagnostics();
            logger.info("FJL shutdown complete");
            logger.close();
        } catch (Exception e) {
            System.err.println("[FJL] Shutdown error: " + e);
            e.printStackTrace(System.err);
        }
    }

    private void setPhase(LifecyclePhase phase) {
        this.phase = phase;
        logger.info("Lifecycle phase: " + phase);
        if (eventBus != null) {
            eventBus.publish(new LifecycleEvent(phase));
        }
    }

    private void setPluginState(PluginContainerImpl c, PluginState state) {
        PluginState prev = c.getState();
        c.setState(state);
        eventBus.publish(new PluginStateEvent(c.getId(), prev, state));
    }

    private void cleanupFailedLoad(PluginContainerImpl container) {
        if (runtimeServices!=null) runtimeServices.releaseOwner(container.getId());
        List<FJLPlugin> instances = container.getInstances();
        for (int i = instances.size() - 1; i >= 0; i--) {
            try {
                instances.get(i).onShutdown();
            } catch (Exception cleanupError) {
                logger.error("Failed cleaning up partially loaded plugin " + container.getId(), cleanupError);
            }
        }
        ClassLoader classLoader = container.getClassLoader();
        if (classLoader != null) {
            eventBus.unregisterAll(classLoader);
            services.unregisterAll(classLoader);
        }
        if (classLoader instanceof PluginClassLoader pluginClassLoader) {
            try {
                pluginClassLoader.close();
            } catch (IOException cleanupError) {
                logger.warn("Failed closing classloader after load failure for " + container.getId(), cleanupError);
            }
        }
        container.setClassLoader(null);
    }

    private void writeDiagnostics() {
        try {
            new DiagnosticsWriter().write(
                    paths.getDiagnosticsDir(),
                    loaderVersion,
                    gameBuild,
                    environment,
                    paths.getGameRoot(),
                    paths.getZomboidHome(),
                    isSafeMode(),
                    instrumentation != null,
                    pluginManager.getInternalAll(),
                    transformationResults(),
                    failureCause,
                    getStartupPayloadDiagnostics(),
                    gameHookChecks,
                    compatibilityFallback
            );
        } catch (Exception e) {
            if (logger != null) {
                logger.error("Failed writing diagnostics", e);
            }
        }
    }

    private void writeCrash(Throwable t) {
        try {
            String ts = DateTimeFormatter.ofPattern("yyyyMMdd-HHmmss")
                    .withZone(ZoneOffset.UTC)
                    .format(Instant.now());
            Path crash = paths.getLogsDir().resolve("fjl-crash-" + ts + ".log");
            StringBuilder sb = new StringBuilder();
            sb.append("FJL crash at ").append(Instant.now()).append('\n');
            sb.append(t).append('\n');
            for (StackTraceElement el : t.getStackTrace()) {
                sb.append("  at ").append(el).append('\n');
            }
            Throwable c = t.getCause();
            while (c != null) {
                sb.append("Caused by: ").append(c).append('\n');
                for (StackTraceElement el : c.getStackTrace()) {
                    sb.append("  at ").append(el).append('\n');
                }
                c = c.getCause();
            }
            Files.writeString(crash, sb.toString());
            logger.error("Crash log written to " + crash);
        } catch (Exception e) {
            System.err.println("[FJL] Failed to write crash log: " + e);
        }
    }

    public FJLLoggerImpl getLogger() {
        return logger;
    }

    public PluginManagerImpl getPluginManager() {
        return pluginManager;
    }

    public ZombieBuddyRuntime getZombieBuddyRuntime() {
        return zombieBuddyRuntime;
    }

    public LifecyclePhase getPhase() {
        return phase;
    }

    public FJLEnvironment getEnvironment() {
        return environment;
    }

    public EventBusImpl getEventBus() {
        return eventBus;
    }

    public String getFailureCause() {
        return failureCause;
    }

    public boolean isSafeMode() { return config.isSafeMode() || compatibilityFallback != null; }

    public Map<String, Object> getStartupPayloadDiagnostics() {
        return startupPayloadPolicy == null ? Map.of() : startupPayloadPolicy.diagnostics();
    }

    /** Records a late Java initializer failure so the save guard cannot admit a partial mod. */
    public synchronized void markPluginRuntimeFailed(String id, Throwable failure) {
        if (pluginManager == null) return;
        PluginContainerImpl plugin = pluginManager.getInternal(id);
        if (plugin == null) return;
        refusePlugin(plugin, "Runtime initialization failed: " + failure, failure);
        boolean changed;
        do {
            changed = false;
            for (PluginContainerImpl dependent : loadOrder) {
                if (dependent.getState() == PluginState.FAILED) continue;
                String rejected = dependent.getManifest().getDepends().keySet().stream()
                        .filter(key -> pluginManager.getInternal(key) != null
                                && pluginManager.getInternal(key).getState() == PluginState.FAILED)
                        .findFirst().orElse(null);
                if (rejected != null) {
                    refusePlugin(dependent, "Runtime dependency failed: " + rejected, null);
                    changed = true;
                }
            }
        } while (changed);
        writeDiagnostics();
    }

    private List<String> transformationResults() {
        List<String> results = new ArrayList<>();
        if (transformEngine != null) {
            for (String override : transformEngine.installedClassOverrideStage().getSelectedOverrides()) {
                results.add("OVERRIDE:" + override);
            }
            results.addAll(transformEngine.getResults());
        }
        results.addAll(FJLMixinBootstrap.getTransformationResults());
        return List.copyOf(results);
    }
}
