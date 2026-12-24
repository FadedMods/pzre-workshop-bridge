package com.fadedmods.fjl.core.multiplayer;

import com.fadedmods.fjl.api.LoaderConstants;
import com.fadedmods.fjl.api.PluginEnvironment;
import org.junit.jupiter.api.Test;

import java.util.List;
import java.util.concurrent.atomic.AtomicLong;

import static org.junit.jupiter.api.Assertions.assertFalse;
import static org.junit.jupiter.api.Assertions.assertTrue;

class MultiplayerHandshakeServiceTest {

    private static final String HASH_A = "a".repeat(64);
    private static final String HASH_B = "b".repeat(64);

    @Test
    void acceptsFreshExactResponseAndRejectsReplay() {
        AtomicLong clock = new AtomicLong(1_000L);
        var server = List.of(entry(HASH_A));
        var service = new MultiplayerHandshakeService(
                server, false, 5_000L, clock::get, () -> "nonce-0123456789abcdef");
        var challenge = service.begin("7:alice");
        var accepted = service.validate(
                "7:alice", challenge.protocolVersion(), challenge.nonce(), LoaderConstants.VERSION,
                PluginManifestDigest.toJson(server));
        assertTrue(accepted.accepted(), accepted.message());

        var replay = service.validate(
                "7:alice", challenge.protocolVersion(), challenge.nonce(), LoaderConstants.VERSION,
                PluginManifestDigest.toJson(server));
        assertFalse(replay.accepted());
        assertTrue(replay.message().contains("no pending challenge"));
    }

    @Test
    void rejectsWrongNonceProtocolLoaderAndHash() {
        AtomicLong clock = new AtomicLong(1_000L);
        var server = List.of(entry(HASH_A));
        var service = new MultiplayerHandshakeService(
                server, false, 5_000L, clock::get, () -> "nonce-0123456789abcdef");

        var challenge = service.begin("7:alice");
        assertFalse(service.validate("7:alice", 99, challenge.nonce(), LoaderConstants.VERSION,
                PluginManifestDigest.toJson(server)).accepted());

        challenge = service.begin("7:alice");
        assertFalse(service.validate("7:alice", challenge.protocolVersion(), "wrong-nonce-123456",
                LoaderConstants.VERSION, PluginManifestDigest.toJson(server)).accepted());

        challenge = service.begin("7:alice");
        assertFalse(service.validate("7:alice", challenge.protocolVersion(), challenge.nonce(), "99.0.0",
                PluginManifestDigest.toJson(server)).accepted());

        challenge = service.begin("7:alice");
        var hashMismatch = service.validate("7:alice", challenge.protocolVersion(), challenge.nonce(),
                LoaderConstants.VERSION, PluginManifestDigest.toJson(List.of(entry(HASH_B))));
        assertFalse(hashMismatch.accepted());
        assertTrue(hashMismatch.message().contains("hash_mismatch"), hashMismatch.message());
    }

    @Test
    void expiresMissingResponse() {
        AtomicLong clock = new AtomicLong(1_000L);
        var service = new MultiplayerHandshakeService(
                List.of(), false, 5_000L, clock::get, () -> "nonce-0123456789abcdef");
        service.begin("7:alice");
        clock.set(6_001L);
        assertTrue(service.isExpired("7:alice"));
        assertFalse(service.isExpired("7:alice"));
    }

    private static PluginManifestDigest.PluginEntry entry(String hash) {
        return new PluginManifestDigest.PluginEntry(
                "faded.example.hello", "1.0.0", hash, PluginEnvironment.BOTH, true, false);
    }
}
