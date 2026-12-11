package pzre.bridge;

import com.fadedmods.fjl.api.FJLLogger;
import com.fadedmods.fjl.api.LoaderConstants;
import com.fadedmods.fjl.api.PluginState;
import com.fadedmods.fjl.api.game.FJLGameCompatibility;
import com.fadedmods.fjl.api.runtime.FJLRuntime;
import com.fadedmods.fjl.core.multiplayer.PluginManifestDigest;
import com.fadedmods.fjl.core.plugin.PluginContainerImpl;
import com.fadedmods.fjl.core.runtime.RuntimeServices;
import com.fadedmods.fjl.core.service.ServiceRegistry;
import com.google.gson.Gson;
import java.io.IOException;
import java.nio.file.Path;
import java.time.Duration;
import java.util.Arrays;
import java.util.List;
import java.util.Map;
import java.util.Set;

/** Hosts FJL's opt-in services on the fork's simulation thread. */
public final class FjlRuntimeHost implements FJLRuntime, RuntimeServices.Host {
    private static final Gson JSON = new Gson();
    private static final String INACTIVE = "{\"active\":false,\"owners\":0,\"pendingTasks\":0,\"workerThreads\":0,\"recording\":false}";
    private static volatile String pluginManifest = PluginManifestDigest.toJson(List.of());
    private static volatile FjlRuntimeHost instance;

    private final RuntimeServices runtime;
    private Set<String> watchedEvents = Set.of();
    private boolean tick;
    private boolean attached;
    private boolean inWorld;
    private long world;

    private FjlRuntimeHost(FJLLogger logger, Path home) {
        runtime = new RuntimeServices(logger, home, false);
    }

    static void prepare(ServiceRegistry services, FJLLogger logger, Path home) {
        services.register(FJLGameCompatibility.class, new BridgeGameCompatibility());
        services.registerLazy(FJLRuntime.class, () -> {
            var host = new FjlRuntimeHost(logger, home);
            instance = host;
            return host;
        });
    }

    static void releaseOwner(String id) {
        if (instance != null) instance.runtime.releaseOwner(id);
    }

    static void shutdown() {
        PopulationAuthority.stop();
        if (instance != null) instance.runtime.close();
    }

    static void publishPluginManifest(List<PluginContainerImpl> plugins) {
        pluginManifest = PluginManifestDigest.toJson(PluginManifestDigest.fromPlugins(plugins));
        PopulationAuthority.pluginReady(plugins.stream().filter(plugin ->
            "deadflow.population".equals(plugin.getId()) && plugin.getState() == PluginState.GAME_READY)
            .findFirst().map(PluginContainerImpl::getClassLoader).orElse(null));
    }

    public static String pluginManifest() { return pluginManifest; }

    public static String loaderVersion() { return LoaderConstants.VERSION; }

    public static void frame(boolean playerReady, boolean playing, long world, boolean dispatchTick) {
        if (playerReady && playing && dispatchTick) {
            NativeActors.completeSimulationFrame();
            NativeActors.preupdateCharacters(world);
        }
        PopulationAuthority.frame(playerReady, playing, world, dispatchTick);
        var host = instance;
        if (host == null) return;
        if (host.inWorld && (!playerReady || host.world != world)) {
            host.runtime.resetSession();
            host.inWorld = false;
        }
        if (!playerReady || !playing) return;
        if (!host.attached) {
            host.runtime.attach(host);
            host.attached = true;
        }
        if (!host.inWorld) {
            host.inWorld = true;
            host.world = world;
            if (host.watchedEvents.contains("OnGameStart")) host.runtime.event("OnGameStart", List.of());
        }
        if (host.tick && dispatchTick) host.runtime.tick();
    }

    public static String capturePopulationCheckpoint(long world) throws ReflectiveOperationException, IOException {
        return PopulationAuthority.checkpoint(world);
    }

    public static Object callJava(String owner, String name, Object[] args) {
        var host = instance;
        if (host == null || !host.attached) throw new IllegalStateException("FJL gameplay runtime is unavailable");
        return host.runtime.call(owner, name, Arrays.asList(args));
    }

    public static String runtimeStatus() {
        var host = instance;
        return host == null || !host.attached ? INACTIVE : JSON.toJson(host.runtime.status());
    }

    @Override public Owner owner(String id) { return runtime.owner(id); }
    @Override public Map<String, Object> status() { return runtime.status(); }
    @Override public boolean hasCapability(String name) {
        return !"channels.v1".equals(name) && runtime.hasCapability(name);
    }

    @Override public Recording record(Duration duration, long bytes) {
        return runtime.record(duration, bytes);
    }

    @Override public void configure(boolean tick, boolean network, Set<String> events, boolean active) {
        this.tick = tick;
        this.watchedEvents = Set.copyOf(events);
    }

    @Override public void send(Object peer, String envelope) {
        throw new UnsupportedOperationException("FJL channels require a PZ: RE multiplayer binding");
    }
}
