package pzre.bridge;

import com.fadedmods.fjl.api.FJLEnvironment;
import com.fadedmods.fjl.api.FJLGameBuild;
import com.fadedmods.fjl.api.FJLPlugin;
import com.fadedmods.fjl.api.FJLVersion;
import com.fadedmods.fjl.api.LoaderConstants;
import com.fadedmods.fjl.api.PluginState;
import com.fadedmods.fjl.core.classloading.PluginClassLoader;
import com.fadedmods.fjl.core.compat.zombiebuddy.ZombieBuddyDiscovery;
import com.fadedmods.fjl.core.compat.zombiebuddy.ZombieBuddyRuntime;
import com.fadedmods.fjl.core.config.PropertiesConfig;
import com.fadedmods.fjl.core.discovery.DiscoveredPlugin;
import com.fadedmods.fjl.core.event.EventBusImpl;
import com.fadedmods.fjl.core.log.FJLLoggerImpl;
import com.fadedmods.fjl.core.manifest.PluginManifestParser;
import com.fadedmods.fjl.core.path.FJLPathsImpl;
import com.fadedmods.fjl.core.plugin.PluginContainerImpl;
import com.fadedmods.fjl.core.plugin.PluginContextImpl;
import com.fadedmods.fjl.core.plugin.PluginManagerImpl;
import com.fadedmods.fjl.core.resolve.DependencyResolver;
import com.fadedmods.fjl.core.service.ServiceRegistry;
import com.fadedmods.fjl.core.util.HashUtil;
import com.fadedmods.fjl.mixin.FJLMixinBootstrap;
import com.fadedmods.fjl.transform.compat.GameBuildReader;
import java.io.IOException;
import java.nio.file.AtomicMoveNotSupportedException;
import java.nio.file.Files;
import java.nio.file.LinkOption;
import java.nio.file.Path;
import java.nio.file.StandardCopyOption;
import java.util.ArrayList;
import java.util.Collections;
import java.util.HashSet;
import java.util.HashMap;
import java.util.List;
import java.util.Locale;
import java.util.Map;
import se.krka.kahlua.vm.KahluaTable;
import zombie.Lua.LuaManager;
import zombie.core.skinnedmodel.advancedanimation.AdvancedAnimator;
import zombie.gameStates.ChooseGameInfo;

public final class LegacyBoot {
    private record Source(String kind, String owner, Path path, Path auditArchive, String javaPackage) {}

    @FunctionalInterface
    private interface PluginCallback {
        void run(FJLPlugin plugin) throws Exception;
    }

    private static final FJLVersion LOADER = FJLVersion.parse(LoaderConstants.VERSION);
    private static final FJLEnvironment ENVIRONMENT = FJLEnvironment.CLIENT;
    private static final int FAILED = 0;
    private static final int READY = 1;
    private static final int SKIPPED = 2;
    private static boolean menu;
    private static native void startLua();
    private static native void noteJava(String name, int status, String detail);

    private final FJLPathsImpl paths;
    private final FJLLoggerImpl log;
    private final FJLGameBuild build;
    private final PluginManagerImpl manager = new PluginManagerImpl();
    private final ServiceRegistry services = new ServiceRegistry();
    private final EventBusImpl events;
    private final Path wardrobeFile;
    private final Path itemTable;
    private final Map<String, String> itemAliases;

    private LegacyBoot(Path root, Path runtime, String stock, List<Path> stockJars, Path wardrobeFile, Path itemTable,
                       Map<String, String> itemAliases) throws IOException {
        paths = new FJLPathsImpl(root, runtime.resolve("legacy"));
        paths.ensureDirectories();
        log = new FJLLoggerImpl("PZRE-Java", paths.getLogsDir().resolve("legacy-java.log"), false);
        events = new EventBusImpl(log);
        String version = switch (stock.split("\\.").length) {
            case 1 -> stock + ".0.0";
            case 2 -> stock + ".0";
            default -> stock;
        };
        build = stockBuild(version, stockJars);
        this.wardrobeFile = wardrobeFile;
        this.itemTable = itemTable;
        this.itemAliases = Map.copyOf(itemAliases);
        FjlRuntimeHost.prepare(services, log, paths.getLoaderHome());
    }

    private FJLGameBuild stockBuild(String selected, List<Path> stockJars) {
        for (Path jar : stockJars) {
            try {
                var detected = GameBuildReader.readForReport(jar, log);
                if (detected.isPresent() && detected.get().getVersion().equals(selected)) {
                    log.info("Stock API build " + detected.get().getRaw() + " from " + jar);
                    return detected.get();
                }
            } catch (LinkageError unavailable) {
                log.warn("The bundled FJL runtime could not inspect the stock API revision", unavailable);
                break;
            }
        }
        return FJLGameBuild.parse(selected);
    }

    public static byte[] run(String profile) throws IOException {
        Path root = Path.of("").toAbsolutePath();
        // Java audio mods bind FMOD through the stock integration library staged
        // beside the fork executable. Load it from the system class loader so its
        // JNI exports resolve for the game's FMOD binding classes.
        try {
            Path fmod = root.resolve("fmodintegration64.dll");
            if (Files.isRegularFile(fmod)) System.load(fmod.toString());
        } catch (Throwable ignored) {
        }
        Path runtime = root.resolve("workshop-bridge/runtime");
        List<Source> sources = new ArrayList<>();
        List<String> active = new ArrayList<>();
        List<String> selected = new ArrayList<>();
        List<Path> mediaRoots = new ArrayList<>();
        List<Path> stockJars = new ArrayList<>();
        Path wardrobe = root.resolve("data/zombie/wardrobe.zmsh.cbor");
        Path items = root.resolve("data/items/items.txt");
        Path icons = root.resolve("data/textures/items/icons.png");
        var itemIcons = new java.util.HashMap<String,String>();
        Path playerGraph = root.resolve("data/anim/player.json");
        var itemAliases = new HashMap<String, String>();
        String stock = null;
        for (String line : Files.readAllLines(Path.of(profile))) {
            String[] fields = line.split("\t", -1);
            switch (fields[0]) {
                case "stock" -> {
                    if (fields.length != 2 || fields[1].isEmpty())
                        throw new IOException("Invalid stock game version");
                    stock = fields[1];
                }
                case "stock-jar" -> {
                    if (fields.length != 2 || fields[1].isEmpty())
                        throw new IOException("Invalid stock game archive");
                    stockJars.add(Path.of(fields[1]));
                }
                case "active", "mod" -> {
                    if (fields.length != 2 || fields[1].isEmpty())
                        throw new IOException("Invalid Java mod selection");
                    (fields[0].equals("active") ? active : selected).add(fields[1]);
                }
                case "media-root" -> {
                    if (fields.length == 2 && !fields[1].isEmpty()) mediaRoots.add(Path.of(fields[1]));
                }
                case "fjl", "zb" -> {
                    boolean audit = fields[0].equals("zb") && fields.length == 5;
                    if ((!audit && fields.length != 3) || fields[1].isEmpty() || fields[2].isEmpty())
                        throw new IOException("Invalid legacy Java selection");
                    sources.add(new Source(fields[0], fields[1], Path.of(fields[2]),
                            audit ? Path.of(fields[3]) : null, audit ? fields[4] : ""));
                }
                case "asset" -> {
                    if (fields.length == 3) {
                        if (fields[1].equals("data/zombie/wardrobe.zmsh.cbor"))
                            wardrobe = profileAsset(root, runtime, fields[2]);
                        if (fields[1].equals("data/items/items.txt"))
                            items = profileAsset(root, runtime, fields[2]);
                        if (fields[1].equals("data/textures/items/icons.png"))
                            icons = profileAsset(root, runtime, fields[2]);
                        if (fields[1].equals("data/anim/player.json"))
                            playerGraph = profileAsset(root, runtime, fields[2]);
                    }
                }
                case "item-text" -> {
                    if (fields.length == 4 && fields[2].equals("icon")) itemIcons.put(fields[1], fields[3]);
                }
                case "item-module" -> {
                    if (fields.length == 4) itemAliases.put(fields[1], fields[2] + "." + fields[3]);
                }
                default -> { }
            }
        }
        if (stock == null) throw new IOException("Cannot determine the selected stock Build 42 version");
        Path stockItemMedia = null;
        for (Path jar : stockJars) {
            if (jar.getFileName() != null && jar.getFileName().toString().equalsIgnoreCase("projectzomboid.jar")
                    && jar.getParent() != null) {
                System.setProperty("fjl.game.root", stockReferenceRoot(runtime, jar).toString());
                stockItemMedia = jar.getParent().resolve("media");
                break;
            }
        }
        zombie.ZomboidFileSystem.setMediaRoots(stockItemMedia, mediaRoots);
        var activeIds = active.isEmpty() ? selected : active;
        ChooseGameInfo.setBridgeLayers(activeIds, mediaRoots);
        ItemHeadConditions.load(stockItemMedia, mediaRoots);
        zombie.core.textures.Texture.loadItemAtlas(items, icons, itemAliases, itemIcons);
        AdvancedAnimator.setBridgePlayerGraph(playerGraph);
        return new LegacyBoot(root, runtime, stock, stockJars, wardrobe, items, itemAliases).start(sources, activeIds);
    }

    private static Path stockReferenceRoot(Path runtime, Path jar) throws IOException {
        // FJL treats loose classes in the game root as runtime overrides. Keep stock
        // classes in the reference JAR so mixin preflight inspects the bridge classes.
        Path view = runtime.resolve("stock-reference");
        Files.createDirectories(view);
        stageStockFile(view.resolve("projectzomboid.jar"), jar);
        Path nativeDll = jar.getParent() == null ? null : jar.getParent().resolve("PZPopMan64.dll");
        if (nativeDll != null && Files.isRegularFile(nativeDll)) {
            stageStockFile(view.resolve("PZPopMan64.dll"), nativeDll);
            stageStockFile(view.resolve("natives").resolve("PZPopMan64.dll"), nativeDll);
        }
        String libraryPath = System.getProperty("java.library.path", "");
        String directory = view.toString();
        if (!libraryPath.startsWith(directory))
            System.setProperty("java.library.path", directory + java.io.File.pathSeparator + libraryPath);
        return view;
    }

    private static void stageStockFile(Path destination, Path source) throws IOException {
        if (Files.isRegularFile(destination, LinkOption.NOFOLLOW_LINKS) &&
                !Files.isSameFile(destination, source) && Files.mismatch(source, destination) == -1)
            return;

        Files.createDirectories(destination.getParent());
        Path pending = Files.createTempFile(destination.getParent(), ".stock-", ".tmp");
        try {
            Files.copy(source, pending, StandardCopyOption.REPLACE_EXISTING);
            try {
                Files.move(pending, destination, StandardCopyOption.REPLACE_EXISTING, StandardCopyOption.ATOMIC_MOVE);
            } catch (AtomicMoveNotSupportedException ignored) {
                Files.move(pending, destination, StandardCopyOption.REPLACE_EXISTING);
            }
        } finally {
            Files.deleteIfExists(pending);
        }
    }

    private static Path profileAsset(Path root, Path runtime, String value) throws IOException {
        Path source = root.resolve(value).normalize();
        if (!source.startsWith(runtime) || !source.toRealPath().startsWith(runtime.toRealPath()))
            throw new IOException("Profile asset is outside the bridge runtime");
        return source;
    }

    public static boolean menuEnabled() {
        return menu;
    }

    private byte[] start(List<Source> sources, List<String> activeMods) throws IOException {
        var fjl = new ArrayList<DiscoveredPlugin>();
        var zb = new ArrayList<DiscoveredPlugin>();
        var parser = new PluginManifestParser();
        var audit = new PatchInventory(log);
        for (Source source : sources) {
            if (source.auditArchive() != null)
                audit.inspect(source.owner(), source.auditArchive(), source.javaPackage());
            try {
                if (source.kind().equals("zb")) {
                    var plugin = ZombieBuddyDiscovery.discover(source.path(), source.owner(), build.getVersion());
                    if (plugin == null || !plugin.getZombieBuddyMetadata().modId().equals(source.owner()))
                        throw new IOException("Could not resolve the original Java metadata");
                    if (source.auditArchive() != null && !Files.isSameFile(plugin.getJarPath(), source.auditArchive()))
                        throw new IOException("The resolved Java JAR differs from the selected Build 42 package");
                    if (!ENVIRONMENT.allows(plugin.getManifest().getEnvironment())) {
                        noteJava(source.owner(), SKIPPED, "This Java archive is for " + plugin.getManifest().getEnvironment());
                        continue;
                    }
                    zb.add(plugin);
                } else {
                    var manifest = parser.parseJar(source.path());
                    if (!ENVIRONMENT.allows(manifest.getEnvironment())) {
                        String reason = manifest.getId() + " declares " + manifest.getEnvironment() + " and the bridge is running as " + ENVIRONMENT;
                        noteJava(manifest.getId(), SKIPPED, reason);
                        log.info(reason);
                        continue;
                    }
                    if (!manifest.supportsBuild(build))
                        throw new IOException(manifest.getId() + " excludes stock build " + build.getVersion());
                    fjl.add(new DiscoveredPlugin(source.path(), manifest, HashUtil.sha256(source.path()), source.owner(), false));
                }
            } catch (Exception | LinkageError failure) {
                String reason = failureDetail(failure);
                String name = source.kind().equals("fjl") ? source.owner() + " / " + source.path().getFileName() : source.owner();
                noteJava(name, FAILED, reason);
                log.warn("Skipped Java for " + source.owner() + ": " + reason);
            }
        }
        audit.write(paths.getLogsDir().resolve("patch-targets.tsv"));
        if (fjl.isEmpty() && zb.isEmpty()) {
            LuaManager.setBridgeModSelection(activeMods);
            startLua();
            return null;
        }

        var instrument = InstrumentationAgent.get();
        var resolver = new DependencyResolver(log, LOADER);
        var order = resolver.resolve(fjl);
        order.getRefusals().forEach((id, reason) -> {
            noteJava(id, FAILED, reason);
            log.warn("Skipped FJL plugin " + id + ": " + reason);
        });
        var runnable = new ArrayList<DiscoveredPlugin>();
        var neededBeforeLua = new HashSet<String>();
        int worldHooks = 0;
        for (var plugin : order.getLoadOrder()) {
            try {
                if (plugin.getManifest().isTransforming()) {
                    var preflight = FJLMixinBootstrap.preflightPlugin(plugin.getJarPath(), plugin.getManifest(),
                            ENVIRONMENT, build, log);
                    PatchInventory.requireFieldRedirects(plugin.getJarPath(), preflight.configResources(),
                            ENVIRONMENT.name().toLowerCase(Locale.ROOT));
                    FJLMixinBootstrap.initialize(instrument, log, ENVIRONMENT, false);
                    var registration = FJLMixinBootstrap.registerPreflight(preflight, log);
                    if (!registration.registeredConfigs().isEmpty()) neededBeforeLua.add(plugin.getId());
                    if (!registration.registeredConfigs().isEmpty()) {
                        try {
                            worldHooks |= PatchInventory.worldHooks(plugin.getJarPath(), registration.registeredConfigs());
                        } catch (IOException | RuntimeException inspectionFailure) {
                            log.warn("Could not resolve world targets for " + plugin.getId(), inspectionFailure);
                        }
                    }
                }
                runnable.add(plugin);
            } catch (Exception | LinkageError failure) {
                noteJava(plugin.getId(), FAILED, failureDetail(failure));
                log.warn("Skipped FJL plugin " + plugin.getId() + ": " + failure.getMessage());
            }
        }
        int lifecycle = worldHooks & (NativeWorldLifecycle.INIT | NativeWorldLifecycle.UPDATE | NativeWorldLifecycle.CLOSE);
        if (lifecycle != 0)
            NativeWorldLifecycle.enable(lifecycle);
        if ((worldHooks & NativeWorldLifecycle.RENDER) != 0)
            NativeWorld.enableCellRendering();
        NativeWorldLifecycle.enableActorCallbacks(worldHooks);
        LuaManager.setBridgeModSelection(activeMods);

        var zombieBuddy = prepareZombieBuddy(instrument, zb);

        var wardrobe = new Wardrobe(wardrobeFile);
        wardrobe.expose();
        try {
            wardrobe.installOutfits(itemTable, itemAliases);
        } catch (IOException | RuntimeException failure) {
            log.warn("The active native outfit definitions could not be loaded", failure);
        }
        var containers = runnable.stream().map(PluginContainerImpl::new).toList();
        containers.forEach(manager::add);
        for (int i = containers.size() - 1; i >= 0; --i) {
            var container = containers.get(i);
            if (neededBeforeLua.contains(container.getId()))
                neededBeforeLua.addAll(container.getManifest().getDepends().keySet());
        }
        var early = containers.stream().filter(container -> neededBeforeLua.contains(container.getId())).toList();
        var late = containers.stream().filter(container -> !neededBeforeLua.contains(container.getId())).toList();
        startFjl(early, wardrobe);
        FjlRuntimeHost.publishPluginManifest(containers);
        startLua();
        startFjl(late, wardrobe);
        if (zombieBuddy != null) {
            var checkpoint = wardrobe.checkpoint();
            try {
                // Audio mods expect the game's FMOD state to exist before they start,
                // as in a stock boot. Bring the real FMOD manager up first.
                try {
                    var managerType = Class.forName("fmod.fmod.FMODManager");
                    var instance = managerType.getField("instance").get(null);
                    if (instance != null) managerType.getMethod("init").invoke(instance);
                } catch (Throwable fmodFailure) {
                    log.warn("FMOD startup for Java audio mods failed", fmodFailure);
                }
                zombieBuddy.startMods(zb.stream().map(p -> p.getZombieBuddyMetadata().modId()).toList());
                Game.finishItemEdits(true);
            } catch (Exception | LinkageError failure) {
                Game.finishItemEdits(false);
                wardrobe.restore(checkpoint);
                log.warn("ZombieBuddy startup failed", failure);
            }
            var statuses = ZombieBuddyRuntime.getModStatuses();
            for (var plugin : zb) {
                String owner = plugin.getZombieBuddyMetadata().modId();
                var status = statuses.get(owner);
                noteJava(owner, status != null && status.loaded() ? READY : FAILED,
                        status != null ? status.reason() : "ZombieBuddy did not report startup");
            }
            menu = statuses.values().stream().anyMatch(ZombieBuddyRuntime.ModStatus::loaded);
            if (menu) StockGameLoopDriver.enable();
        }
        advanceFjl(containers, wardrobe, PluginState.ENABLED, PluginState.GAME_READY, FJLPlugin::onGameReady);
        prepareWorldLuaBindings();
        FjlRuntimeHost.publishPluginManifest(containers);
        var shutdown = new ArrayList<PluginContainerImpl>();
        for (var container : containers) {
            if (container.getState() != PluginState.GAME_READY) {
                noteJava(container.getId(), FAILED, container.getSkipReason());
                continue;
            }
            noteJava(container.getId(), READY, "GAME_READY");
            log.info("Started FJL plugin " + container.getId() + " from " + container.getJarPath());
            menu |= container.isTransforming();
            shutdown.add(container);
        }
        if (!shutdown.isEmpty()) {
            Collections.reverse(shutdown);
            Runtime.getRuntime().addShutdownHook(new Thread(() -> {
                LuaManager.setBridgeLuaFileListener(null);
                FjlRuntimeHost.shutdown();
                shutdown.forEach(this::disable);
            }, "pzre-fjl-shutdown"));
        }
        return wardrobe.render();
    }

    private ZombieBuddyRuntime prepareZombieBuddy(java.lang.instrument.Instrumentation instrument,
                                                  List<DiscoveredPlugin> selected) {
        if (selected.isEmpty()) return null;
        try {
            var runtime = new ZombieBuddyRuntime(instrument, log, paths.getLoaderHome());
            runtime.installHooks(selected);
            var refused = runtime.prepareSelected(selected);
            refused.forEach((id, reason) -> log.warn("Skipped ZombieBuddy mod " + id + ": " + reason));
            for (var plugin : selected) {
                if (!plugin.getZombieBuddyMetadata().modId().equals("KJCharacterStudio") ||
                        !plugin.getZombieBuddyMetadata().packageName().equals("kjcs") ||
                        !refused.containsKey(plugin.getId())) continue;
                try {
                    CharacterRotation.bind(plugin.getJarPath());
                    log.info("Original KJ Java entry point registered its preview API from " + plugin.getJarPath());
                } catch (Exception | LinkageError failure) {
                    log.warn("Could not start the KJ Character Studio preview API", failure);
                }
            }
            runtime.startPreloads();
            return runtime;
        } catch (Exception | LinkageError failure) {
            String reason = "ZombieBuddy adapter preparation failed: " + failureDetail(failure);
            for (var plugin : selected)
                noteJava(plugin.getZombieBuddyMetadata().modId(), FAILED, reason);
            log.warn(reason, failure);
            return null;
        } finally {
            Game.finishItemEdits(false);
        }
    }

    private void prepareWorldLuaBindings() {
        var depths = manager.getInternal("faded.fadeddepths");
        if (depths == null || depths.getState() != PluginState.GAME_READY ||
                !depths.getManifest().getVersion().toString().equals("1.1.3")) return;
        try {
            ClassLoader loader = depths.getClassLoader();
            var bridge = Class.forName("com.fadedmods.fadeddepths.lua.LuaBridge", false, loader);
            var pluginType = Class.forName("com.fadedmods.fadeddepths.FadedDepthsPlugin", false, loader);
            var installer = bridge.getMethod("install", pluginType);
            var plugin = depths.getInstances().stream().filter(pluginType::isInstance).findFirst().orElse(null);
            if (plugin == null) return;
            LuaManager.setBridgeLuaFileListener(path -> {
                String module = path.replace('\\', '/').toLowerCase(Locale.ROOT);
                if (!module.endsWith("/fadeddepths/javabridge.lua") ||
                        !(LuaManager.env.rawget("FadedDepths") instanceof KahluaTable namespace) ||
                        !(namespace.rawget("Java") instanceof KahluaTable api) ||
                        !(api.rawget("_state") instanceof KahluaTable state) ||
                        Boolean.TRUE.equals(state.rawget("bound"))) return;
                try {
                    // The original plugin caches its first Lua binding for the JVM lifetime.
                    installer.invoke(null, plugin);
                } catch (ReflectiveOperationException failure) {
                    throw new IllegalStateException("Faded Depths could not restore its original Lua exports", failure);
                }
                if (!Boolean.TRUE.equals(state.rawget("bound")))
                    throw new IllegalStateException("Faded Depths rejected the restored Lua exports");
            });
        } catch (ReflectiveOperationException | LinkageError failure) {
            log.warn("Could not connect the Faded Depths Lua reload binding", failure);
        }
    }

    private static String failureDetail(Throwable failure) {
        String message = failure.getMessage();
        if (message == null || message.isBlank()) message = failure.toString();
        return message.length() > 480 ? message.substring(0, 480) + "…" : message;
    }

    private void startFjl(List<PluginContainerImpl> containers, Wardrobe wardrobe) {
        for (var container : containers) loadFjl(container, wardrobe);
        advanceFjl(containers, wardrobe, PluginState.LOADED, PluginState.ENABLED, FJLPlugin::onEnable);
    }

    private void loadFjl(PluginContainerImpl container, Wardrobe wardrobe) {
        var checkpoint = wardrobe.checkpoint();
        try {
            var manifest = container.getManifest();
            var loader = new PluginClassLoader(container.getId(), container.getJarPath(),
                    ClassLoader.getSystemClassLoader(), manifest.isTransforming());
            container.setClassLoader(loader);
            for (var parent : dependencies(container, PluginState.LOADED)) {
                loader.addDependency((PluginClassLoader) parent.getClassLoader());
            }
            var entrypoints = new ArrayList<>(manifest.getEntrypoints("common"));
            entrypoints.addAll(manifest.getEntrypoints("client"));
            var pluginLog = log.getChild(container.getId());
            Path data = paths.getPluginDataDir(container.getId());
            Files.createDirectories(data);
            var config = new PropertiesConfig(data.resolve("config.properties"), pluginLog);
            var context = new PluginContextImpl(container, manager, ENVIRONMENT, pluginLog,
                    events, paths, config, services, LOADER, build, false, false);
            for (String entry : entrypoints) {
                var type = Class.forName(entry, true, loader).asSubclass(FJLPlugin.class);
                var instance = type.getDeclaredConstructor().newInstance();
                container.addInstance(instance);
                instance.onLoad(context);
            }
            FpeVulkanBridge.attach(services, loader, pluginLog);
            container.setState(PluginState.LOADED);
            Game.finishItemEdits(true);
        } catch (Exception | LinkageError failure) {
            fail(container, wardrobe, checkpoint, failure);
        }
    }

    private List<PluginContainerImpl> dependencies(PluginContainerImpl container, PluginState state) throws IOException {
        var dependencies = new ArrayList<PluginContainerImpl>();
        for (String id : container.getManifest().getDepends().keySet()) {
            if (id.equals(LoaderConstants.FJL_DEPENDENCY_ID)) continue;
            PluginContainerImpl dependency = manager.getInternal(id);
            if (dependency == null || !reached(dependency.getState(), state))
                throw new IOException("FJL dependency did not reach " + state + ": " + id);
            dependencies.add(dependency);
        }
        return dependencies;
    }

    private static boolean reached(PluginState actual, PluginState requested) {
        return actual == requested ||
                (actual == PluginState.GAME_READY && requested == PluginState.ENABLED) ||
                ((actual == PluginState.ENABLED || actual == PluginState.GAME_READY) && requested == PluginState.LOADED);
    }

    private void advanceFjl(List<PluginContainerImpl> containers, Wardrobe wardrobe,
                            PluginState current, PluginState next, PluginCallback callback) {
        for (var container : containers) {
            if (container.getState() != current) continue;
            var checkpoint = wardrobe.checkpoint();
            try {
                dependencies(container, next);
                for (var instance : container.getInstances()) callback.run(instance);
                container.setState(next);
                container.setEnabledFlag(true);
                Game.finishItemEdits(true);
            } catch (Exception | LinkageError failure) {
                fail(container, wardrobe, checkpoint, failure);
            }
        }
    }

    private void fail(PluginContainerImpl container, Wardrobe wardrobe, Wardrobe.Snapshot snapshot, Throwable failure) {
        disable(container);
        FjlRuntimeHost.releaseOwner(container.getId());
        Game.finishItemEdits(false);
        wardrobe.restore(snapshot);
        container.setState(PluginState.FAILED);
        container.setSkipReason(failureDetail(failure));
        log.warn("Skipped FJL plugin " + container.getId(), failure);
    }

    private void disable(PluginContainerImpl container) {
        for (var instance : container.getInstances()) {
            try {
                instance.onDisable();
                instance.onShutdown();
            } catch (Exception | LinkageError failure) {
                log.warn("FJL shutdown failed for " + container.getId(), failure);
            }
        }
        ClassLoader loader = container.getClassLoader();
        if (loader instanceof PluginClassLoader pluginLoader) {
            FpeVulkanBridge.detach(loader);
            events.unregisterAll(loader);
            services.unregisterAll(loader);
            try {
                pluginLoader.close();
            } catch (IOException failure) {
                log.warn("Could not close FJL plugin " + container.getId(), failure);
            }
        }
        container.setEnabledFlag(false);
        container.setState(PluginState.DISABLED);
    }
}
