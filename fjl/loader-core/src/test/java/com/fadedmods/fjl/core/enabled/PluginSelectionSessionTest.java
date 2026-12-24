package com.fadedmods.fjl.core.enabled;

import com.fadedmods.fjl.api.*;
import com.fadedmods.fjl.core.compat.zombiebuddy.ZombieBuddyMetadata;
import com.fadedmods.fjl.core.discovery.DiscoveredPlugin;
import com.fadedmods.fjl.core.discovery.DiscoveryRefusal;
import com.fadedmods.fjl.core.log.FJLLoggerImpl;
import com.fadedmods.fjl.core.plugin.PluginContainerImpl;
import org.junit.jupiter.api.Test;
import org.junit.jupiter.api.io.TempDir;
import java.nio.file.*;
import java.util.*;
import static org.junit.jupiter.api.Assertions.*;

class PluginSelectionSessionTest {
    @TempDir Path home;

    @Test void reportsEnableDisableAndChangedJarButNotUnrelatedLuaMods() {
        DiscoveredPlugin plugin = plugin("abc");
        var session = configure(plugin, PluginState.SKIPPED);
        assertTrue(session.check("LuaOnly", "menu").compatible());
        var enable = session.check("Deadflow\nLuaOnly", "menu");
        assertFalse(enable.compatible());
        assertTrue(enable.restartPossible());
        assertTrue(enable.message().contains("Deadflow"));
        session = configure(plugin, PluginState.LOADED);
        assertTrue(session.check("Deadflow", "save|Sandbox|test").compatible());
        assertTrue(session.check("", "menu").restartPossible());
        var loaded = container(plugin, PluginState.LOADED);
        session.configure(resolver(), () -> List.of(plugin("changed")), List.of(loaded), home, FJLEnvironment.CLIENT);
        assertTrue(session.check("Deadflow", "menu").restartPossible());
    }

    @Test void refusalBlocksSaveWithoutRestartLoop() {
        var session = configure(plugin("abc"), PluginState.FAILED);
        var check = session.check("Deadflow", "save|Sandbox|test");
        assertFalse(check.compatible());
        assertFalse(check.restartPossible());
        assertTrue(check.message().contains("refused"));
        assertTrue(session.check("", "menu").compatible());
    }

    @Test void refusalIncludesBoundedCauseWithoutChangingSelectionOrRestartPolicy() {
        DiscoveredPlugin plugin = plugin("abc");
        var failed = container(plugin, PluginState.FAILED);
        failed.setSkipReason("preflight: MethodDelegation patches are unsupported: com/csi/ZombieProneStancePatch");
        var session = new PluginSelectionSession();
        session.configure(resolver(), () -> List.of(plugin), List.of(failed), home, FJLEnvironment.CLIENT);
        var result = session.check("Deadflow", "save|Sandbox|test");
        assertFalse(result.compatible());
        assertFalse(result.restartPossible());
        assertTrue(result.message().contains(failed.getSkipReason()));
        assertTrue(session.check("LuaOnly", "menu").compatible());

        failed.setSkipReason("broken\n\t" + "x".repeat(2000));
        String message = session.check("Deadflow", "menu").message();
        assertFalse(message.contains("\n"));
        assertFalse(message.contains("\t"));
        assertTrue(message.length() < 1200);
        assertTrue(message.contains("see fjl-latest.log"));
        failed.setSkipReason(null);
        assertTrue(session.check("Deadflow", "menu").message().contains("Plugin initialization failed"));

        session.configure(resolver(), () -> List.of(plugin("new-bytes")), List.of(failed), home, FJLEnvironment.CLIENT);
        assertTrue(session.check("Deadflow", "menu").restartPossible(), "A replacement JAR must not inherit an old refusal");
    }

    @Test void staleRestartNoticeDoesNotReportAProcessWasScheduled() {
        var session = configure(plugin("abc"), PluginState.LOADED);
        var result = session.scheduleRestart("Deadflow", "menu");
        assertFalse(result.compatible(), "Lua uses this success flag to decide whether to quit");
        assertFalse(result.restartPossible());
        assertTrue(result.message().contains("no restart was scheduled"));
        assertFalse(Files.exists(home.resolve("FadedJavaLoader/next-session.json")));
    }

    @Test void compatibleJavaDoesNotDependOnAnAvailableReconnectAddress() {
        var session = configure(plugin("abc"), PluginState.LOADED);
        assertTrue(session.check("Deadflow", "server|").compatible());
        assertFalse(session.check("", "server|").restartPossible());
    }

    @Test void newGameRestartPreservesChosenLuaModOrderAndCase() throws Exception {
        var selected = new LinkedHashSet<>(List.of("Z-last-alphabetically", "CaseSensitiveMod", "A-first"));
        ModSelectionRequest.write(home, "default", selected, "newGame");
        var resolver = resolver();
        resolver.resolve(List.of());
        assertEquals(List.copyOf(selected), List.copyOf(resolver.getStartupRequest().modIds()));
        var session = new PluginSelectionSession();
        session.configure(resolver, List::of, List.of(), home, FJLEnvironment.CLIENT);
        assertEquals("Z-last-alphabetically\nCaseSensitiveMod\nA-first", session.getResumeMods());
    }

    @Test void restartIntentIsUsedOnceWithoutChangingMenuOrSave() throws Exception {
        Files.createDirectories(home.resolve("mods"));
        Files.writeString(home.resolve("mods/default.txt"), "mod = LuaOnly,\n");
        ModSelectionRequest.write(home, "default", Set.of("Deadflow"), "save|Sandbox|My save");
        var resolver = resolver();
        var plugin = plugin("abc");
        assertTrue(resolver.resolve(List.of(plugin)).get(plugin.getId()).enabled());
        assertEquals("save|Sandbox|My save", resolver.getStartupRequest().target());
        assertFalse(Files.exists(home.resolve("FadedJavaLoader/next-session.json")));
        assertFalse(resolver().resolve(List.of(plugin)).get(plugin.getId()).enabled());
        assertEquals("mod = LuaOnly,\n", Files.readString(home.resolve("mods/default.txt")));
        assertFalse(Files.exists(home.resolve("Saves")));
    }

    @Test void expiredRestartAndUnsafeTargetsAreRejected() throws Exception {
        ModSelectionRequest.write(home, "default", Set.of("Deadflow"), "menu");
        Path file = home.resolve("FadedJavaLoader/next-session.json");
        Files.writeString(file, Files.readString(file).replaceFirst("\"createdAt\":\\d+", "\"createdAt\":0"));
        assertFalse(resolver().resolve(List.of(plugin("abc"))).get("deadflow.population").enabled());
        assertThrows(IllegalArgumentException.class, () -> ModSelectionRequest.write(home, "default", Set.of(), "save|Sandbox|../test"));
        assertThrows(IllegalArgumentException.class, () -> ModSelectionRequest.write(home, "default", Set.of(), "server|host';calc:16261"));
        assertThrows(IllegalArgumentException.class, () -> ModSelectionRequest.write(home, "default", Set.of(), "server|host:99999"));
    }

    @Test void invalidProfileBlocksWorldAndRestartProcessIsFixedSteamOnly() throws Exception {
        var session = configure(plugin("abc"), PluginState.LOADED);
        Path profile = home.resolve("FadedJavaLoader/profiles/default.json");
        Files.createDirectories(profile.getParent());
        Files.writeString(profile, "broken");
        assertFalse(session.check("Deadflow", "menu").compatible());
        assertFalse(session.check("Deadflow", "menu").restartPossible());
        List<String> command = PluginSelectionSession.restartCommand(12345, "menu");
        if (System.getProperty("os.name").toLowerCase().contains("win")) {
            assertTrue(command.contains("Hidden"));
            String script = new String(Base64.getDecoder().decode(command.get(command.size() - 1)), java.nio.charset.StandardCharsets.UTF_16LE);
            assertTrue(script.contains("Wait-Process -Id 12345"));
            assertTrue(script.contains("steam://rungameid/108600"));
        }
    }

    @Test void restartNoticeSummarizesVeryLargeChanges() {
        var changed = new TreeSet<String>();
        for (int i = 0; i < 200; i++) changed.add("Some Very Long Mod Name Number " + i);
        String message = PluginSelectionSession.summarizeChanged(changed);
        assertTrue(message.startsWith("Restart to activate Java for: "));
        assertTrue(message.length() < 400, message);
        assertTrue(message.contains("and ") && message.contains(" more"), message);
        assertEquals("Restart to activate Java for: OnlyOne",
                PluginSelectionSession.summarizeChanged(new TreeSet<>(List.of("OnlyOne"))));
    }

    @Test void duplicateZombieBuddyLoaderFailureBlocksSelectionRegardlessOfProviderFlag() {
        DiscoveredPlugin csi = zombieBuddyPlugin();
        var failed = container(csi, PluginState.FAILED);
        failed.setSkipReason("Duplicate Java loader: ZombieBuddy is active. Remove its launch hook and fully restart with FJL alone");
        var refusal = new DiscoveryRefusal(csi.getJarPath(), Set.of("ControllerSupportImproved"), "", false, null,
                "ZombieBuddy discovery failed: unsupported", true);
        var session = new PluginSelectionSession();
        for (boolean provider : List.of(false, true)) {
            session.configure(resolver(), () -> List.of(csi), List.of(failed), home, FJLEnvironment.CLIENT,
                    List::of, provider);
            var check = session.check("ControllerSupportImproved", "server|ashes.example:16261");
            assertFalse(check.compatible(), check.message());
            assertFalse(check.restartPossible(), "A duplicate loader cannot be repaired by repeating the same launch");
            assertTrue(check.message().contains("Duplicate Java loader"), check.message());
            assertTrue(session.check("LuaOnly", "menu").compatible());

            session.configure(resolver(), () -> List.of(csi), List.of(failed), home, FJLEnvironment.CLIENT,
                    () -> List.of(refusal), provider);
            check = session.check("ControllerSupportImproved", "menu");
            assertFalse(check.compatible());
            assertFalse(check.restartPossible());
            assertTrue(check.message().contains("ZombieBuddy discovery failed"), check.message());
        }
    }

    private PluginSelectionSession configure(DiscoveredPlugin plugin, PluginState state) {
        var session = new PluginSelectionSession();
        session.configure(resolver(), () -> List.of(plugin), List.of(container(plugin, state)), home, FJLEnvironment.CLIENT);
        return session;
    }
    private PluginContainerImpl container(DiscoveredPlugin plugin, PluginState state) {
        var container = new PluginContainerImpl(plugin);
        container.setState(state);
        return container;
    }
    private EnabledModResolver resolver() {
        return new EnabledModResolver(FJLLoggerImpl.bootstrap(false), home.resolve("FadedJavaLoader/profiles"), home, "default", null, FJLEnvironment.CLIENT);
    }
    private DiscoveredPlugin zombieBuddyPlugin() {
        Path modRoot = home.resolve("mods/ControllerSupportImproved");
        var manifest = new PluginManifest(1, "zb.controllersupportimproved", "Controller Support Improved", FJLVersion.parse("1.0.0"), "",
                List.of(), PluginEnvironment.CLIENT, FJLVersion.parse("0.4.0"), List.of(), Map.of(), Map.of(), Map.of(), Map.of(),
                List.of(), true, false);
        return new DiscoveredPlugin(modRoot.resolve("42/media/java/csi.jar"), manifest, "c".repeat(64), "test", false,
                new ZombieBuddyMetadata("ControllerSupportImproved", "com.csi", modRoot.resolve("42/mod.info"), null, null, false));
    }
    private DiscoveredPlugin plugin(String hash) {
        var manifest = new PluginManifest(1, "deadflow.population", "Deadflow", FJLVersion.parse("1.0.0"), "", List.of(),
                PluginEnvironment.BOTH, FJLVersion.parse("0.3.0"), List.of("42.20.*"), Map.of(), Map.of(), Map.of(), Map.of(), List.of(), true, true);
        return new DiscoveredPlugin(home.resolve("mods/Deadflow/42/java/deadflow.jar"), manifest, hash, "test", false);
    }
}
