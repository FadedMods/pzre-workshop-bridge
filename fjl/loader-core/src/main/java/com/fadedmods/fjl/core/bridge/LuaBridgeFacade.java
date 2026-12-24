package com.fadedmods.fjl.core.bridge;

import com.fadedmods.fjl.api.FJLEnvironment;
import com.fadedmods.fjl.api.LoaderConstants;
import com.fadedmods.fjl.api.PluginState;
import com.fadedmods.fjl.api.game.FJLGameCompatibility;
import com.fadedmods.fjl.api.game.FJLGameCompatibility.PlayerScope;
import com.fadedmods.fjl.core.LoaderEngine;
import com.fadedmods.fjl.core.multiplayer.MultiplayerHandshakeService;
import com.fadedmods.fjl.core.multiplayer.PluginManifestDigest;
import com.fadedmods.fjl.core.plugin.PluginContainerImpl;
import com.fadedmods.fjl.core.plugin.PluginManagerImpl;
import com.google.gson.JsonArray;
import com.google.gson.JsonObject;

import java.util.ArrayList;
import java.util.List;
import java.util.Locale;
import java.util.Optional;

/**
 * Narrow bridge exposed to Lua. It deliberately does not expose filesystem, process execution,
 * reflection, classloading, arbitrary networking, or plugin objects.
 */
public final class LuaBridgeFacade {

    public static final LuaBridgeFacade INSTANCE = new LuaBridgeFacade();

    private volatile MultiplayerHandshakeService handshakeService;
    private volatile FJLEnvironment environment = FJLEnvironment.UNKNOWN;

    private LuaBridgeFacade() {
    }

    public synchronized void configure(FJLEnvironment environment, List<PluginContainerImpl> plugins) {
        this.environment = environment == null ? FJLEnvironment.UNKNOWN : environment;
        if (this.environment != FJLEnvironment.SERVER) {
            handshakeService = null;
            return;
        }
        boolean allowOptionalBoth = truthy(firstNonBlank(
                System.getProperty("fjl.multiplayer.allowOptionalBoth"),
                System.getenv("FJL_MP_ALLOW_OPTIONAL_BOTH"),
                "false"
        ));
        long timeout = parseTimeout(firstNonBlank(
                System.getProperty("fjl.multiplayer.handshakeTimeoutMs"),
                System.getenv("FJL_MP_HANDSHAKE_TIMEOUT_MS"),
                Long.toString(MultiplayerHandshakeService.DEFAULT_TIMEOUT_MILLIS)
        ));
        handshakeService = new MultiplayerHandshakeService(
                PluginManifestDigest.fromPlugins(plugins), allowOptionalBoth, timeout);
    }

    public boolean isAvailable() {
        LoaderEngine engine = LoaderEngine.getInstance();
        return LoaderEngine.isStarted() && engine != null && engine.getFailureCause() == null;
    }

    public String getLoaderVersion() {
        return LoaderConstants.VERSION;
    }

    public boolean isSafeMode() {
        LoaderEngine engine = LoaderEngine.getInstance();
        return engine != null && engine.isSafeMode();
    }

    public boolean supportsGameCapability(String capability) {
        return gameCompatibility().filter(game -> game.supports(capability)).isPresent();
    }

    public Integer getGamePlayerCount(String capability) {
        for (PlayerScope scope : PlayerScope.values()) {
            if (!scope.capability().equals(capability)) continue;
            return gameCompatibility().filter(game -> game.supports(capability))
                    .map(game -> game.getPlayers(scope).size()).orElse(null);
        }
        return null;
    }

    private Optional<FJLGameCompatibility> gameCompatibility() {
        LoaderEngine engine = LoaderEngine.getInstance();
        return engine == null || engine.isSafeMode() || engine.getFailureCause() != null
                ? Optional.empty() : engine.getGameCompatibility();
    }

    public int getProtocolVersion() {
        return MultiplayerHandshakeService.PROTOCOL_VERSION;
    }

    public String getPluginManifestJson() {
        LoaderEngine engine = LoaderEngine.getInstance();
        if (engine == null || engine.getPluginManager() == null) {
            return "{\"schemaVersion\":1,\"plugins\":[]}";
        }
        PluginManagerImpl manager = engine.getPluginManager();
        List<PluginContainerImpl> plugins = new ArrayList<>(manager.getInternalAll());
        return PluginManifestDigest.toJson(PluginManifestDigest.fromPlugins(plugins));
    }

    public String getStatusText() {
        if (!isAvailable()) {
            return "FJL: not available";
        }
        return "FJL v" + getLoaderVersion() + " active";
    }

    /** Refusals remain visible while independent plugins and the bridge continue running. */
    public String getRefusedPluginsJson() {
        JsonArray result = new JsonArray();
        for (PluginContainerImpl plugin : refusedPlugins()) {
            JsonObject entry = new JsonObject();
            entry.addProperty("id", plugin.getId());
            entry.addProperty("name", plugin.getName());
            entry.addProperty("reason", boundedReason(plugin));
            result.add(entry);
        }
        return result.toString();
    }

    public String getRefusalText() {
        List<PluginContainerImpl> refused = refusedPlugins();
        if (refused.isEmpty()) {
            return "";
        }
        StringBuilder result = new StringBuilder("Java plugins refused:");
        for (PluginContainerImpl plugin : refused) {
            result.append('\n').append(plugin.getName()).append(" (").append(plugin.getId())
                    .append("): ").append(boundedReason(plugin));
        }
        return result.toString();
    }

    private static List<PluginContainerImpl> refusedPlugins() {
        LoaderEngine engine = LoaderEngine.getInstance();
        if (engine == null || engine.getPluginManager() == null) {
            return List.of();
        }
        return engine.getPluginManager().getInternalAll().stream()
                .filter(plugin -> plugin.getState() == PluginState.FAILED)
                .sorted(java.util.Comparator.comparing(PluginContainerImpl::getId))
                .toList();
    }

    private static String boundedReason(PluginContainerImpl plugin) {
        String reason = plugin.getSkipReason();
        if (reason == null || reason.isBlank()) {
            return "Plugin initialization failed; see fjl-latest.log";
        }
        return reason.length() <= 1024 ? reason : reason.substring(0, 1024);
    }

    /** Returns null when compatible, otherwise a bounded human-readable mismatch message. */
    public String compareManifests(String serverJson, String clientJson) {
        try {
            List<PluginManifestDigest.PluginEntry> server = PluginManifestDigest.parseJson(serverJson);
            List<PluginManifestDigest.PluginEntry> client = PluginManifestDigest.parseJson(clientJson);
            List<PluginManifestDigest.Mismatch> mismatches =
                    PluginManifestDigest.compare(server, client, false);
            return mismatches.isEmpty() ? null : PluginManifestDigest.formatKickMessage(mismatches);
        } catch (RuntimeException e) {
            return "FJL plugin mismatch: failed to parse manifests: " + safeMessage(e);
        }
    }

    public MultiplayerHandshakeService.Challenge beginHandshake(String clientKey) {
        return requireServerHandshake().begin(clientKey);
    }

    public MultiplayerHandshakeService.Validation validateHandshake(
            String clientKey,
            int protocolVersion,
            String nonce,
            String clientLoaderVersion,
            String clientManifestJson
    ) {
        return requireServerHandshake().validate(
                clientKey, protocolVersion, nonce, clientLoaderVersion, clientManifestJson);
    }

    public boolean isHandshakeExpired(String clientKey) {
        return requireServerHandshake().isExpired(clientKey);
    }

    public void forgetHandshake(String clientKey) {
        requireServerHandshake().forget(clientKey);
    }

    public String getServerDigest() {
        MultiplayerHandshakeService service = handshakeService;
        return service == null ? "" : service.getServerDigest();
    }

    public long getHandshakeTimeoutMillis() {
        MultiplayerHandshakeService service = handshakeService;
        return service == null ? MultiplayerHandshakeService.DEFAULT_TIMEOUT_MILLIS : service.getTimeoutMillis();
    }

    public boolean isServerEnforcementConfigured() {
        return environment == FJLEnvironment.SERVER && handshakeService != null;
    }

    public boolean disconnectPlayer(Object player, String reason) {
        LoaderEngine engine = LoaderEngine.getInstance();
        if (engine == null || engine.getLogger() == null || environment != FJLEnvironment.SERVER) {
            return false;
        }
        return PzServerConnectionController.disconnect(player, reason, engine.getLogger());
    }

    private MultiplayerHandshakeService requireServerHandshake() {
        MultiplayerHandshakeService service = handshakeService;
        if (environment != FJLEnvironment.SERVER || service == null) {
            throw new IllegalStateException("multiplayer handshake is only available on an initialized server");
        }
        return service;
    }

    private static long parseTimeout(String value) {
        try {
            long parsed = Long.parseLong(value);
            if (parsed < 1_000L || parsed > 120_000L) {
                throw new IllegalArgumentException("outside 1000..120000");
            }
            return parsed;
        } catch (RuntimeException e) {
            throw new IllegalArgumentException("Invalid multiplayer handshake timeout: " + value, e);
        }
    }

    private static boolean truthy(String value) {
        String normalized = value == null ? "" : value.trim().toLowerCase(Locale.ROOT);
        return normalized.equals("1") || normalized.equals("true")
                || normalized.equals("yes") || normalized.equals("on");
    }

    private static String firstNonBlank(String... values) {
        for (String value : values) {
            if (value != null && !value.isBlank()) {
                return value.trim();
            }
        }
        return "";
    }

    private static String safeMessage(Throwable throwable) {
        String message = throwable.getMessage();
        if (message == null || message.isBlank()) {
            return throwable.getClass().getSimpleName();
        }
        return message.length() <= 512 ? message : message.substring(0, 512);
    }
}
