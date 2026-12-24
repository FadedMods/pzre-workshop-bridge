package com.fadedmods.fjl.core.enabled;

import com.fadedmods.fjl.api.*;
import com.fadedmods.fjl.core.compat.zombiebuddy.ZombieBuddyMetadata;
import com.fadedmods.fjl.core.discovery.DiscoveredPlugin;
import com.fadedmods.fjl.core.log.FJLLoggerImpl;
import com.fadedmods.fjl.core.plugin.PluginContainerImpl;
import org.junit.jupiter.api.Test;
import org.junit.jupiter.api.io.TempDir;

import java.nio.file.Files;
import java.nio.file.Path;
import java.util.*;

import static org.junit.jupiter.api.Assertions.*;

class MultiplayerClientSelectionTest {
    @TempDir Path home;
    private final List<List<String>> launched = new ArrayList<>();

    @Test void restartUsesExactlyTheCheckedServerAndLoadedClientSelectionWithoutChangingMenuMods() throws Exception {
        var client = plugin("client", "ClientOwner", PluginEnvironment.CLIENT, false);
        var server = plugin("shared", "ServerOwner", PluginEnvironment.BOTH, false);
        Path defaults = home.resolve("mods/default.txt");
        Files.writeString(defaults, "mod = OriginalMenuChoice,\n");
        var session = session(List.of(client, server), List.of(container(client, PluginState.GAME_READY), container(server, PluginState.SKIPPED)));
        var check = session.check("ServerOwner\nServerLua", "server|example.test:16261");
        assertFalse(check.compatible());
        assertTrue(check.restartPossible());
        assertTrue(check.message().contains("Plugin shared"), check.message());
        assertFalse(check.message().contains("Plugin client"), check.message());
        assertTrue(session.scheduleRestart("ServerOwner\nServerLua", "server|example.test:16261").compatible());
        assertEquals(1, launched.size());
        var request = ModSelectionRequest.consume(home, "default", FJLLoggerImpl.bootstrap(false));
        assertNotNull(request);
        assertEquals(List.of("ServerOwner", "ServerLua", "ClientOwner"), List.copyOf(request.modIds()));
        assertEquals("server|example.test:16261", request.target());
        assertEquals("mod = OriginalMenuChoice,\n", Files.readString(defaults));
    }

    @Test void nativeAndBuddyClientJavaSurviveBothJoinTargetsButSaveAndNewGameRemainExact() throws Exception {
        var nativeClient = plugin("native", "NativeClient", PluginEnvironment.CLIENT, false);
        var buddyClient = plugin("buddy", "BuddyClient", PluginEnvironment.CLIENT, true);
        var session = session(List.of(nativeClient, buddyClient), List.of(
                container(nativeClient, PluginState.ENABLED), container(buddyClient, PluginState.LOADED)));
        for (String target : List.of("server", "server|example.test:16261"))
            assertTrue(session.check("OnlyServerLua", target).compatible(), target);
        for (String target : List.of("menu", "newGame", "save|Sandbox|ExistingSave")) {
            var check = session.check("OnlyServerLua", target);
            assertFalse(check.compatible(), target);
            assertTrue(check.restartPossible(), target);
        }
        assertTrue(session.check("NativeClient\nBuddyClient", "save|Sandbox|ExistingSave").compatible());
    }

    @Test void sharedUnselectedAndInitiallyFailedPluginsAreNotRetained() throws Exception {
        var client = plugin("client", "ClientOwner", PluginEnvironment.CLIENT, false);
        var shared = plugin("shared", "SharedOwner", PluginEnvironment.BOTH, false);
        var unselected = plugin("unselected", "UnselectedClient", PluginEnvironment.CLIENT, false);
        var failed = plugin("failed", "FailedClient", PluginEnvironment.CLIENT, true);
        var session = session(List.of(client, shared, unselected, failed), List.of(container(client, PluginState.ENABLED),
                container(shared, PluginState.ENABLED), container(unselected, PluginState.SKIPPED), container(failed, PluginState.FAILED)));
        var check = session.check("ServerLua", "server");
        assertTrue(check.restartPossible(), check.message());
        assertTrue(check.message().contains("Plugin shared"), check.message());
        assertFalse(check.message().contains("Plugin client"), check.message());
        assertTrue(session.scheduleRestart("ServerLua", "server").compatible());
        var request = ModSelectionRequest.consume(home, "default", FJLLoggerImpl.bootstrap(false));
        assertEquals(Set.of("ServerLua", "ClientOwner"), request.modIds());
    }

    @Test void explicitNativeDisableOverridesClientRetention() throws Exception {
        var client = plugin("client", "ClientOwner", PluginEnvironment.CLIENT, false);
        var session = session(List.of(client), List.of(container(client, PluginState.ENABLED)));
        Path profile = home.resolve("FadedJavaLoader/profiles/default.json");
        Files.createDirectories(profile.getParent());
        Files.writeString(profile, "{\"schemaVersion\":2,\"pluginSource\":\"modList\",\"disabledPlugins\":[\"client\"]}");
        assertTrue(session.check("ServerLua", "server").restartPossible());
        assertTrue(session.scheduleRestart("ServerLua", "server").compatible());
        assertEquals(Set.of("ServerLua"), ModSelectionRequest.consume(home, "default", FJLLoggerImpl.bootstrap(false)).modIds());
    }

    @Test void failureAfterConfigurationStaysVisibleEvenWhenServerOmitsClientOwner() throws Exception {
        var client = plugin("client", "ClientOwner", PluginEnvironment.CLIENT, false);
        var failedAtStartup = plugin("startup", "StartupFailure", PluginEnvironment.CLIENT, false);
        var live = container(client, PluginState.GAME_READY);
        var session = session(List.of(client, failedAtStartup), List.of(live, container(failedAtStartup, PluginState.FAILED)));
        assertTrue(session.check("ServerLua", "server").compatible());
        live.setState(PluginState.FAILED);
        live.setEnabledFlag(false);
        live.setSkipReason("onGameReady failed: fixture failure");
        var check = session.check("ServerLua", "server");
        assertFalse(check.compatible());
        assertFalse(check.restartPossible());
        assertTrue(check.message().contains("fixture failure"), check.message());
        assertFalse(session.scheduleRestart("ServerLua", "server").compatible());
        assertTrue(launched.isEmpty());
        assertFalse(Files.exists(home.resolve("FadedJavaLoader/next-session.json")));
    }

    @Test void anotherJavaJarUnderTheSamePzOwnerCannotBeAddedByClientRetention() throws Exception {
        var client = plugin("client", "CombinedOwner", PluginEnvironment.CLIENT, false);
        for (PluginState state : List.of(PluginState.ENABLED, PluginState.SKIPPED, PluginState.FAILED)) {
            var other = plugin("other", "CombinedOwner", state == PluginState.ENABLED ? PluginEnvironment.BOTH : PluginEnvironment.CLIENT, false);
            var session = session(List.of(client, other), List.of(container(client, PluginState.ENABLED), container(other, state)));
            assertTrue(session.check("ServerLua", "server").restartPossible());
            assertTrue(session.scheduleRestart("ServerLua", "server").compatible());
            assertEquals(Set.of("ServerLua"), ModSelectionRequest.consume(home, "default", FJLLoggerImpl.bootstrap(false)).modIds());
        }
    }

    @Test void changedClientJarIsRetainedAsASelectionButRequiresAFullRestart() throws Exception {
        var original = plugin("client", "ClientOwner", PluginEnvironment.CLIENT, false);
        var replacement = new DiscoveredPlugin(original.getJarPath(), original.getManifest(), "d".repeat(64), "test", false);
        var session = session(List.of(replacement), List.of(container(original, PluginState.ENABLED)));
        var check = session.check("ServerLua", "server");
        assertFalse(check.compatible());
        assertTrue(check.restartPossible());
        assertTrue(check.message().contains("Plugin client"), check.message());
        assertTrue(session.scheduleRestart("ServerLua", "server").compatible());
        assertEquals(Set.of("ServerLua", "ClientOwner"), ModSelectionRequest.consume(home, "default", FJLLoggerImpl.bootstrap(false)).modIds());
    }

    private PluginSelectionSession session(List<DiscoveredPlugin> plugins, List<PluginContainerImpl> containers) {
        var session = new PluginSelectionSession(command -> launched.add(List.copyOf(command)));
        var resolver = new EnabledModResolver(FJLLoggerImpl.bootstrap(false), home.resolve("FadedJavaLoader/profiles"),
                home, "default", null, FJLEnvironment.CLIENT);
        session.configure(resolver, () -> plugins, containers, home, FJLEnvironment.CLIENT);
        return session;
    }

    private DiscoveredPlugin plugin(String id, String owner, PluginEnvironment environment, boolean buddy) throws Exception {
        Path version = home.resolve("mods").resolve(owner).resolve("42");
        Files.createDirectories(version.resolve("java"));
        Files.writeString(version.resolve("mod.info"), "id=" + owner + "\n");
        var manifest = new PluginManifest(1, id, "Plugin " + id, FJLVersion.parse("1.0.0"), "", List.of(),
                environment, FJLVersion.parse("0.4.0"), List.of("42.*"), Map.of(), Map.of(), Map.of(), Map.of(), List.of(), true, false);
        return new DiscoveredPlugin(version.resolve("java/" + id + ".jar"), manifest, "c".repeat(64), "test", false,
                buddy ? new ZombieBuddyMetadata(owner, "fixture." + id, version.resolve("mod.info"), null, null, false) : null);
    }

    private static PluginContainerImpl container(DiscoveredPlugin plugin, PluginState state) {
        var container = new PluginContainerImpl(plugin);
        container.setState(state);
        return container;
    }
}
