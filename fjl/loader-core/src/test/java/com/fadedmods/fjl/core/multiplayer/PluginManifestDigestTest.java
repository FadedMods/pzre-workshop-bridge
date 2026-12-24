package com.fadedmods.fjl.core.multiplayer;

import com.fadedmods.fjl.api.PluginEnvironment;
import org.junit.jupiter.api.Test;

import java.util.List;

import static org.junit.jupiter.api.Assertions.assertFalse;
import static org.junit.jupiter.api.Assertions.assertThrows;
import static org.junit.jupiter.api.Assertions.assertTrue;

class PluginManifestDigestTest {

    private static final String HASH_A = "a".repeat(64);
    private static final String HASH_B = "b".repeat(64);

    @Test
    void matchingBothPlugins() {
        var server = List.of(new PluginManifestDigest.PluginEntry(
                "faded.example.hello", "1.0.0", HASH_A, PluginEnvironment.BOTH, true, false));
        var client = List.of(new PluginManifestDigest.PluginEntry(
                "faded.example.hello", "1.0.0", HASH_A, PluginEnvironment.BOTH, true, false));
        assertTrue(PluginManifestDigest.compare(server, client, true).isEmpty());
    }

    @Test
    void hashMismatchNamed() {
        var server = List.of(new PluginManifestDigest.PluginEntry(
                "faded.example.hello", "1.0.0", HASH_A, PluginEnvironment.BOTH, true, false));
        var client = List.of(new PluginManifestDigest.PluginEntry(
                "faded.example.hello", "1.0.0", HASH_B, PluginEnvironment.BOTH, true, false));
        var m = PluginManifestDigest.compare(server, client, true);
        assertFalse(m.isEmpty());
        String msg = PluginManifestDigest.formatKickMessage(m);
        assertTrue(msg.contains("hash_mismatch"));
        assertTrue(msg.contains("faded.example.hello"));
    }

    @Test
    void serverOnlyNotRequiredOnClient() {
        var server = List.of(new PluginManifestDigest.PluginEntry(
                "faded.server.only", "1.0.0", HASH_A, PluginEnvironment.SERVER, true, false));
        var client = List.<PluginManifestDigest.PluginEntry>of();
        assertTrue(PluginManifestDigest.compare(server, client, true).isEmpty());
    }

    @Test
    void optionalClientExtraRespectsServerPolicy() {
        var client = List.of(new PluginManifestDigest.PluginEntry(
                "faded.optional.extra", "1.0.0", HASH_A, PluginEnvironment.BOTH, false, false));
        assertTrue(PluginManifestDigest.compare(List.of(), client, true).isEmpty());
        assertFalse(PluginManifestDigest.compare(List.of(), client, false).isEmpty());
    }

    @Test
    void bothPluginCannotMasqueradeAsClientOnly() {
        var server = List.of(new PluginManifestDigest.PluginEntry(
                "faded.example.hello", "1.0.0", HASH_A, PluginEnvironment.BOTH, true, false));
        var client = List.of(new PluginManifestDigest.PluginEntry(
                "faded.example.hello", "1.0.0", HASH_A, PluginEnvironment.CLIENT, true, false));
        assertTrue(PluginManifestDigest.compare(server, client, true).stream()
                .anyMatch(mismatch -> mismatch.reason().equals("environment_mismatch")));
    }

    @Test
    void networkManifestRoundTripsCanonically() {
        var entries = List.of(new PluginManifestDigest.PluginEntry(
                "faded.example.hello", "1.0.0", HASH_A, PluginEnvironment.BOTH, true, false));
        String json = PluginManifestDigest.toJson(entries);
        assertTrue(PluginManifestDigest.parseJson(json).equals(entries));
    }

    @Test
    void networkManifestRejectsDuplicatesAndInvalidHashes() {
        String duplicate = """
                {"schemaVersion":1,"plugins":[
                  {"id":"faded.same","version":"1.0.0","sha256":"%s","environment":"BOTH","required":true,"transforming":false},
                  {"id":"faded.same","version":"1.0.0","sha256":"%s","environment":"BOTH","required":true,"transforming":false}
                ]}
                """.formatted(HASH_A, HASH_A);
        assertThrows(IllegalArgumentException.class, () -> PluginManifestDigest.parseJson(duplicate));

        String invalidHash = """
                {"schemaVersion":1,"plugins":[
                  {"id":"faded.bad","version":"1.0.0","sha256":"abc","environment":"BOTH","required":true,"transforming":false}
                ]}
                """;
        assertThrows(IllegalArgumentException.class, () -> PluginManifestDigest.parseJson(invalidHash));
    }

    @Test
    void networkManifestRejectsOversizedPayload() {
        String json = "{\"schemaVersion\":1,\"plugins\":[],\"padding\":\""
                + "x".repeat(70_000) + "\"}";
        assertThrows(IllegalArgumentException.class, () -> PluginManifestDigest.parseJson(json));
    }
}
