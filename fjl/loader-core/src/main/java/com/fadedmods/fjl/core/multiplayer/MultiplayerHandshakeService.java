package com.fadedmods.fjl.core.multiplayer;

import com.fadedmods.fjl.api.LoaderConstants;

import java.nio.charset.StandardCharsets;
import java.security.MessageDigest;
import java.security.SecureRandom;
import java.util.Base64;
import java.util.List;
import java.util.Map;
import java.util.Objects;
import java.util.concurrent.ConcurrentHashMap;
import java.util.function.LongSupplier;
import java.util.function.Supplier;

/**
 * Server-side challenge/session state for compatibility matching. This prevents stale responses;
 * it is not an anti-cheat proof because the client controls its own report.
 */
public final class MultiplayerHandshakeService {

    public static final int PROTOCOL_VERSION = 1;
    public static final long DEFAULT_TIMEOUT_MILLIS = 10_000L;

    public record Challenge(int protocolVersion, String nonce, long deadlineMillis, String serverDigest) {
    }

    public record Validation(boolean accepted, String message) {
        public static Validation success() {
            return new Validation(true, "FJL plugin manifest accepted");
        }

        public static Validation failure(String message) {
            return new Validation(false, message);
        }
    }

    private record Session(String nonce, long deadlineMillis) {
    }

    private final List<PluginManifestDigest.PluginEntry> serverPlugins;
    private final boolean allowOptionalBothMismatch;
    private final long timeoutMillis;
    private final LongSupplier clock;
    private final Supplier<String> nonceSupplier;
    private final Map<String, Session> sessions = new ConcurrentHashMap<>();
    private final String serverDigest;

    public MultiplayerHandshakeService(
            List<PluginManifestDigest.PluginEntry> serverPlugins,
            boolean allowOptionalBothMismatch,
            long timeoutMillis
    ) {
        this(serverPlugins, allowOptionalBothMismatch, timeoutMillis,
                System::currentTimeMillis, secureNonceSupplier());
    }

    MultiplayerHandshakeService(
            List<PluginManifestDigest.PluginEntry> serverPlugins,
            boolean allowOptionalBothMismatch,
            long timeoutMillis,
            LongSupplier clock,
            Supplier<String> nonceSupplier
    ) {
        this.serverPlugins = List.copyOf(serverPlugins);
        this.allowOptionalBothMismatch = allowOptionalBothMismatch;
        if (timeoutMillis < 1_000L || timeoutMillis > 120_000L) {
            throw new IllegalArgumentException("handshake timeout must be between 1000 and 120000 ms");
        }
        this.timeoutMillis = timeoutMillis;
        this.clock = Objects.requireNonNull(clock, "clock");
        this.nonceSupplier = Objects.requireNonNull(nonceSupplier, "nonceSupplier");
        this.serverDigest = PluginManifestDigest.digestSha256(this.serverPlugins);
    }

    public Challenge begin(String clientKey) {
        String key = validateClientKey(clientKey);
        long now = clock.getAsLong();
        String nonce = nonceSupplier.get();
        if (nonce == null || nonce.length() < 16 || nonce.length() > 256) {
            throw new IllegalStateException("nonce supplier produced an invalid nonce");
        }
        Session session = new Session(nonce, Math.addExact(now, timeoutMillis));
        sessions.put(key, session);
        return new Challenge(PROTOCOL_VERSION, nonce, session.deadlineMillis(), serverDigest);
    }

    public Validation validate(
            String clientKey,
            int protocolVersion,
            String nonce,
            String clientLoaderVersion,
            String clientManifestJson
    ) {
        String key = validateClientKey(clientKey);
        Session session = sessions.remove(key);
        if (session == null) {
            return Validation.failure("FJL handshake rejected: no pending challenge");
        }
        if (clock.getAsLong() > session.deadlineMillis()) {
            return Validation.failure("FJL handshake timed out");
        }
        if (protocolVersion != PROTOCOL_VERSION) {
            return Validation.failure("FJL protocol mismatch: server=" + PROTOCOL_VERSION
                    + " client=" + protocolVersion);
        }
        if (!LoaderConstants.VERSION.equals(clientLoaderVersion)) {
            return Validation.failure("FJL loader version mismatch: server=" + LoaderConstants.VERSION
                    + " client=" + clientLoaderVersion);
        }
        if (nonce == null || !MessageDigest.isEqual(
                session.nonce().getBytes(StandardCharsets.UTF_8),
                nonce.getBytes(StandardCharsets.UTF_8))) {
            return Validation.failure("FJL handshake rejected: challenge nonce mismatch");
        }
        final List<PluginManifestDigest.PluginEntry> clientPlugins;
        try {
            clientPlugins = PluginManifestDigest.parseJson(clientManifestJson);
        } catch (RuntimeException e) {
            return Validation.failure("FJL plugin manifest is invalid: " + safeMessage(e));
        }
        List<PluginManifestDigest.Mismatch> mismatches = PluginManifestDigest.compare(
                serverPlugins, clientPlugins, allowOptionalBothMismatch);
        if (!mismatches.isEmpty()) {
            return Validation.failure(PluginManifestDigest.formatKickMessage(mismatches));
        }
        return Validation.success();
    }

    public boolean isExpired(String clientKey) {
        String key = validateClientKey(clientKey);
        Session session = sessions.get(key);
        if (session == null || clock.getAsLong() <= session.deadlineMillis()) {
            return false;
        }
        return sessions.remove(key, session);
    }

    public void forget(String clientKey) {
        sessions.remove(validateClientKey(clientKey));
    }

    public String getServerDigest() {
        return serverDigest;
    }

    public long getTimeoutMillis() {
        return timeoutMillis;
    }

    private static String validateClientKey(String clientKey) {
        if (clientKey == null || clientKey.isBlank() || clientKey.length() > 512) {
            throw new IllegalArgumentException("invalid multiplayer client key");
        }
        return clientKey;
    }

    private static Supplier<String> secureNonceSupplier() {
        SecureRandom random = new SecureRandom();
        return () -> {
            byte[] bytes = new byte[24];
            random.nextBytes(bytes);
            return Base64.getUrlEncoder().withoutPadding().encodeToString(bytes);
        };
    }

    private static String safeMessage(Throwable throwable) {
        String message = throwable.getMessage();
        if (message == null || message.isBlank()) {
            return throwable.getClass().getSimpleName();
        }
        return message.length() <= 512 ? message : message.substring(0, 512);
    }
}
