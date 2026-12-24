package com.fadedmods.fjl.core.enabled;

import com.fadedmods.fjl.api.FJLEnvironment;
import com.fadedmods.fjl.api.FJLVersion;
import com.fadedmods.fjl.api.PluginEnvironment;
import com.fadedmods.fjl.api.PluginManifest;
import com.fadedmods.fjl.core.compat.zombiebuddy.ZombieBuddyMetadata;
import com.fadedmods.fjl.core.discovery.DiscoveredPlugin;
import com.fadedmods.fjl.core.discovery.DiscoveryRefusal;
import com.fadedmods.fjl.core.log.FJLLoggerImpl;
import org.junit.jupiter.api.Test;
import org.junit.jupiter.api.io.TempDir;

import java.nio.file.Files;
import java.nio.file.Path;
import java.util.List;
import java.util.Map;
import java.util.Set;

import static org.junit.jupiter.api.Assertions.*;

class ZombieBuddyLegacyProfileTest {
    @TempDir Path temporary;

    @Test void unambiguousLegacyEnableStillSelectsItsOwner() throws Exception {
        profile("{\"pluginSource\":\"profile\",\"enabledPlugins\":[\"zb.example.shared\"]}");
        var plugin = plugin("original");
        var decision = resolver().resolveForMods(List.of(plugin), Set.of()).get(plugin.getId());
        assertTrue(decision.enabled());
        assertTrue(decision.source().contains("legacy profile alias"));
    }

    @Test void ambiguousLegacyEnableCannotSelectTwoInstalledAlternatives() throws Exception {
        profile("{\"pluginSource\":\"both\",\"enabledPlugins\":[\"zb.example.shared\"]}");
        var first = plugin("original");
        var second = plugin("fork");
        var decisions = resolver().resolveForMods(List.of(first, second), Set.of("original"));
        assertTrue(decisions.values().stream().noneMatch(EnabledModResolver.Decision::enabled));
        assertTrue(decisions.values().stream().allMatch(d -> d.source().contains("ambiguous legacy profile alias")));
    }

    @Test void ownerSpecificEnableCanChooseOneAlternative() throws Exception {
        var first = plugin("original");
        var second = plugin("fork");
        profile("{\"pluginSource\":\"profile\",\"enabledPlugins\":[\"" + second.getId() + "\"]}");
        var decisions = resolver().resolveForMods(List.of(first, second), Set.of());
        assertFalse(decisions.get(first.getId()).enabled());
        assertTrue(decisions.get(second.getId()).enabled());
    }

    @Test void oldExplicitDisableKeepsEveryPossibleOwnerDisabled() throws Exception {
        profile("{\"pluginSource\":\"both\",\"disabledPlugins\":[\"zb.example.shared\"]}");
        var decisions = resolver().resolveForMods(List.of(plugin("original"), plugin("fork")), Set.of("original", "fork"));
        assertTrue(decisions.values().stream().noneMatch(EnabledModResolver.Decision::enabled));
        assertTrue(decisions.values().stream().allMatch(d -> d.source().contains("legacy profile override")));
    }

    @Test void modListModeDoesNotTurnLegacyInventoryIntoAnEnableOverride() throws Exception {
        profile("{\"pluginSource\":\"modList\",\"enabledPlugins\":[\"zb.example.shared\"]}");
        var plugin = plugin("original");
        assertFalse(resolver().resolveForMods(List.of(plugin), Set.of()).get(plugin.getId()).enabled());
    }

    @Test void legacyOverridesApplyToRejectedCandidatesToo() throws Exception {
        var refusal = new DiscoveryRefusal(temporary.resolve("broken.jar"), Set.of("original"),
                "zb.example.shared.owner.0123456789abcdef", false, PluginEnvironment.CLIENT, "broken", true);
        profile("{\"pluginSource\":\"modList\",\"disabledPlugins\":[\"zb.example.shared\"]}");
        assertFalse(resolver().isRefusalSelected(refusal, Set.of("original")));
        profile("{\"pluginSource\":\"profile\",\"enabledPlugins\":[\"zb.example.shared\"]}");
        assertTrue(resolver().isRefusalSelected(refusal, Set.of()));
    }

    @Test void legacyAliasDoesNotStealAnExistingNativePluginId() throws Exception {
        profile("{\"pluginSource\":\"profile\",\"enabledPlugins\":[\"zb.example.shared\"]}");
        var buddy = plugin("original");
        var manifest = new PluginManifest(1, "zb.example.shared", "Native", FJLVersion.parse("1.0.0"), "", List.of(),
                PluginEnvironment.CLIENT, FJLVersion.parse("0.4.0"), List.of("42.*"), Map.of(), Map.of(),
                Map.of(), Map.of(), List.of(), false, false);
        var nativePlugin = new DiscoveredPlugin(temporary.resolve("native.jar"), manifest, "native", "test", false);
        var decisions = resolver().resolveForMods(List.of(nativePlugin, buddy), Set.of());
        assertTrue(decisions.get(nativePlugin.getId()).enabled());
        assertFalse(decisions.get(buddy.getId()).enabled());
    }

    private void profile(String json) throws Exception {
        Files.createDirectories(temporary.resolve("profiles"));
        Files.writeString(temporary.resolve("profiles/default.json"), json);
    }

    private EnabledModResolver resolver() {
        return new EnabledModResolver(FJLLoggerImpl.bootstrap(false), temporary.resolve("profiles"), temporary,
                "default", null, FJLEnvironment.CLIENT);
    }

    private DiscoveredPlugin plugin(String owner) {
        String id = "zb.example.shared.owner." + owner;
        var manifest = new PluginManifest(1, id, owner, FJLVersion.parse("1.0.0"), "", List.of(),
                PluginEnvironment.CLIENT, FJLVersion.parse("0.4.0"), List.of("42.*"), Map.of(), Map.of(),
                Map.of(), Map.of(), List.of(), true, false);
        var metadata = new ZombieBuddyMetadata(owner, "example.shared", temporary.resolve(owner + "/mod.info"), null, null, false);
        return new DiscoveredPlugin(temporary.resolve(owner + ".jar"), manifest, "hash-" + owner, "test", false, metadata);
    }
}
