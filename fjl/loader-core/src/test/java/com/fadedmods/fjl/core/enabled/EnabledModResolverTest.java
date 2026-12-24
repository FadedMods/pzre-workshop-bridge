package com.fadedmods.fjl.core.enabled;

import com.fadedmods.fjl.api.FJLEnvironment;
import com.fadedmods.fjl.api.FJLVersion;
import com.fadedmods.fjl.api.PluginEnvironment;
import com.fadedmods.fjl.api.PluginManifest;
import com.fadedmods.fjl.core.discovery.DiscoveredPlugin;
import com.fadedmods.fjl.core.discovery.DiscoveryRefusal;
import com.fadedmods.fjl.core.discovery.PluginDiscovery;
import com.fadedmods.fjl.core.log.FJLLoggerImpl;
import org.junit.jupiter.api.Test;
import org.junit.jupiter.api.io.TempDir;

import java.nio.file.Files;
import java.nio.file.Path;
import java.util.List;
import java.util.Map;
import java.util.Set;

import static org.junit.jupiter.api.Assertions.assertFalse;
import static org.junit.jupiter.api.Assertions.assertTrue;
import static org.junit.jupiter.api.Assertions.assertEquals;
import static org.junit.jupiter.api.Assertions.assertThrows;

class EnabledModResolverTest {

    @Test
    void clientDefaultListMatchesModInfoId(@TempDir Path temp) throws Exception {
        Path home = temp.resolve("Zomboid");
        Path modRoot = home.resolve("mods").resolve("FolderName");
        Path jar = modRoot.resolve("42").resolve("java").resolve("plugin.jar");
        Files.createDirectories(jar.getParent());
        Files.writeString(modRoot.resolve("mod.info"), "name=Example\nid=RealModId\n");
        Files.writeString(home.resolve("mods").resolve("default.txt"), """
                VERSION = 1,
                mods
                {
                    mod = \\RealModId,
                }
                """);
        DiscoveredPlugin plugin = plugin(jar, false);
        var decisions = resolver(home, FJLEnvironment.CLIENT, null).resolve(List.of(plugin));
        assertTrue(decisions.get(plugin.getId()).enabled());
    }

    @Test
    void unknownEnabledStateFailsClosedForModJar(@TempDir Path temp) {
        Path home = temp.resolve("Zomboid");
        Path jar = home.resolve("mods/InstalledButDisabled/42/java/plugin.jar");
        DiscoveredPlugin plugin = plugin(jar, false);
        var decisions = resolver(home, FJLEnvironment.CLIENT, null).resolve(List.of(plugin));
        assertFalse(decisions.get(plugin.getId()).enabled());
    }

    @Test
    void build42ServerBackslashIdsAreNormalized(@TempDir Path temp) throws Exception {
        Path home = temp.resolve("Zomboid");
        Files.createDirectories(home.resolve("Server"));
        Files.writeString(home.resolve("Server/server.ini"), "Mods=\\FolderName;\\OtherMod\n");
        DiscoveredPlugin plugin = plugin(home.resolve("mods/FolderName/common/java/plugin.jar"), false);
        var decisions = resolver(home, FJLEnvironment.SERVER, "server").resolve(List.of(plugin));
        assertTrue(decisions.get(plugin.getId()).enabled());
    }

    @Test
    void workshopHybridPluginMatchesEnabledModInfoId(@TempDir Path temp) throws Exception {
        Path home = temp.resolve("Zomboid");
        Files.createDirectories(home.resolve("Server"));
        Files.writeString(home.resolve("Server/servertest.ini"), "Mods=WorkshopHybrid\n");
        Path modRoot = temp.resolve("steamapps/workshop/content/108600/123456789/mods/WorkshopFolder");
        Path jar = modRoot.resolve("42/java/plugin.jar");
        Files.createDirectories(jar.getParent());
        Files.writeString(modRoot.resolve("mod.info"), "name=Workshop Hybrid\nid=WorkshopHybrid\n");

        DiscoveredPlugin plugin = plugin(jar, false);
        var decisions = resolver(home, FJLEnvironment.SERVER, null).resolve(List.of(plugin));

        assertTrue(decisions.get(plugin.getId()).enabled());
    }

    @Test
    void renamedIdsUseEffectiveModInfoForStartupAndRestartSelections(@TempDir Path home) throws Exception {
        Path root = home.resolve("mods/Renamed");
        Path jar = Files.createDirectories(root.resolve("42/java")).resolve("plugin.jar");
        Files.writeString(root.resolve("42/mod.info"), "id=BaseId\nrenamedFromId=BaseAlias\n");
        Files.writeString(Files.createDirectories(root.resolve("42.23")).resolve("mod.info"),
                "id=CurrentId\nrenamedFromId=FormerId\nrenamedFromId=FirstId\n");
        Files.writeString(Files.createDirectories(root.resolve("42.24")).resolve("mod.info"),
                "id=FutureId\nrenamedFromId=FutureAlias\n");
        Files.writeString(home.resolve("mods/default.txt"), "mod = \\FormerId,\n");
        Files.writeString(Files.createDirectories(home.resolve("Server")).resolve("test.ini"), "Mods=FirstId\n");
        var plugin = plugin(jar, false);
        var logger = FJLLoggerImpl.bootstrap(false);
        var discovery = new PluginDiscovery(logger, "42.23.0", true);
        discovery.discover(home.resolve("mods"), null, List.of());
        Path profiles = home.resolve("profiles");
        var client = new EnabledModResolver(logger, profiles, home, "default", null, FJLEnvironment.CLIENT,
                discovery::getModIdAliases);
        var server = new EnabledModResolver(logger, profiles, home, "default", "test", FJLEnvironment.SERVER,
                discovery::getModIdAliases);

        assertEquals("enabled via mod list (CurrentId)", client.resolve(List.of(plugin)).get(plugin.getId()).source());
        assertTrue(server.resolve(List.of(plugin)).get(plugin.getId()).enabled());
        assertFalse(client.resolveForMods(List.of(plugin), Set.of("BaseAlias", "FutureAlias")).get(plugin.getId()).enabled());
        var refusal = new DiscoveryRefusal(jar, Set.of("BaseId"), plugin.getId(), false, null, "Unreadable plugin");
        assertTrue(client.isRefusalSelected(refusal, Set.of("FirstId")));

        ModSelectionRequest.write(home, "default", Set.of("FormerId", "FirstId"), "newGame");
        var restart = new EnabledModResolver(logger, profiles, home, "default", null, FJLEnvironment.CLIENT,
                discovery::getModIdAliases);
        assertTrue(restart.resolve(List.of(plugin)).get(plugin.getId()).enabled());
        assertEquals(Set.of("CurrentId"), restart.getStartupRequest().modIds());
        assertEquals("mod = \\FormerId,\n", Files.readString(home.resolve("mods/default.txt")));
    }

    @Test
    void currentModsAndAmbiguousClaimsTakePrecedenceOverAliases(@TempDir Path home) throws Exception {
        Path root = home.resolve("mods/Renamed");
        Path jar = Files.createDirectories(root.resolve("42/java")).resolve("plugin.jar");
        Files.writeString(root.resolve("42/mod.info"), "id=NewId\nrenamedFromId=ExistingId\nrenamedFromId=AmbiguousId\n");
        Path existing = Files.createDirectories(home.resolve("mods/LuaOnly/42"));
        Files.writeString(existing.resolve("mod.info"), "id=ExistingId\n");
        Path competing = Files.createDirectories(home.resolve("mods/Other/42"));
        Files.writeString(competing.resolve("mod.info"), "id=OtherId\nrenamedFromId=AmbiguousId\n");
        var plugin = plugin(jar, false);
        var logger = FJLLoggerImpl.bootstrap(false);
        var discovery = new PluginDiscovery(logger, "42.23.0", true);
        discovery.discover(home.resolve("mods"), null, List.of());
        var resolver = new EnabledModResolver(logger, home.resolve("profiles"), home, "default", null,
                FJLEnvironment.CLIENT, discovery::getModIdAliases);
        assertFalse(resolver.resolveForMods(List.of(plugin), Set.of("ExistingId", "AmbiguousId")).get(plugin.getId()).enabled());
        assertTrue(resolver.resolveForMods(List.of(plugin), Set.of("NewId")).get(plugin.getId()).enabled());

        Files.writeString(competing.resolve("mod.info"), "id=OtherId\n");
        discovery.discover(home.resolve("mods"), null, List.of());
        assertTrue(resolver.resolveForMods(List.of(plugin), Set.of("AmbiguousId")).get(plugin.getId()).enabled());
    }

    @Test
    void standalonePluginsRemainAlwaysEnabled(@TempDir Path temp) {
        Path home = temp.resolve("Zomboid");
        DiscoveredPlugin plugin = plugin(temp.resolve("game/FadedJavaLoader/plugins/plugin.jar"), true);
        var decisions = resolver(home, FJLEnvironment.CLIENT, null).resolve(List.of(plugin));
        assertTrue(decisions.get(plugin.getId()).enabled());
    }

    @Test
    void migratesStaleInventoryAndNeverUnionsOldSaveLists(@TempDir Path home) throws Exception {
        Path profile = home.resolve("FadedJavaLoader/profiles/default.json");
        Files.createDirectories(profile.getParent());
        String legacy = "{\"schemaVersion\":1,\"enabledPlugins\":[\"faded.test.plugin\"],\"disabledPlugins\":[],\"loadAllDiscovered\":true}";
        Files.writeString(profile, legacy);
        Files.createDirectories(home.resolve("mods"));
        Files.writeString(home.resolve("mods/default.txt"), "VERSION = 1,\nmods\n{\n}\n");
        Files.createDirectories(home.resolve("Saves/Sandbox/old"));
        Files.writeString(home.resolve("Saves/Sandbox/old/mods.txt"), "mod = DisabledMod,\n");
        Files.writeString(home.resolve("latestSave.ini"), "lastsave=Sandbox/old\n");
        var plugin = plugin(home.resolve("mods/DisabledMod/42/java/plugin.jar"), false);
        assertFalse(resolver(home, FJLEnvironment.CLIENT, null).resolve(List.of(plugin)).get(plugin.getId()).enabled());
        assertEquals(legacy, Files.readString(profile.resolveSibling("default.json.pre-mod-list.bak")));
        assertTrue(Files.readString(profile).contains("legacyEnabledPlugins"));
        // An old installer writes the list again: modList mode must remain safe.
        Files.writeString(profile, "{\"pluginSource\":\"modList\",\"enabledPlugins\":[\"faded.test.plugin\"]}");
        assertFalse(resolver(home, FJLEnvironment.CLIENT, null).resolve(List.of(plugin)).get(plugin.getId()).enabled());
    }

    @Test
    void enablingAndDisablingTransformingModFollowsOnlyMenuList(@TempDir Path home) throws Exception {
        Path root = home.resolve("mods/Deadflow");
        Path jar = root.resolve("42/java/plugin.jar");
        Files.createDirectories(jar.getParent());
        Files.writeString(root.resolve("mod.info"), "id=Deadflow\n");
        var base = plugin(jar, false).getManifest();
        var manifest = new PluginManifest(1, "deadflow.population", "Deadflow", base.getVersion(), "", List.of(),
                base.getEnvironment(), base.getMinimumLoaderVersion(), base.getSupportedPZBuilds(), base.getEntrypoints(),
                Map.of("common", List.of("deadflow.mixins.json")), base.getDepends(), Map.of(), List.of(), true, true);
        var plugin = new DiscoveredPlugin(jar, manifest, "abc", "test", false);
        Path defaults = home.resolve("mods/default.txt");
        Files.writeString(defaults, "mod = Deadflow,\n");
        var enabled = resolver(home, FJLEnvironment.CLIENT, null).resolve(List.of(plugin)).get(plugin.getId());
        assertTrue(enabled.enabled());
        assertEquals("enabled via mod list (Deadflow)", enabled.source());
        Files.writeString(defaults, "mods\n{\n}\n");
        assertFalse(resolver(home, FJLEnvironment.CLIENT, null).resolve(List.of(plugin)).get(plugin.getId()).enabled());
    }

    @Test
    void explicitDeveloperOverridesAndDisablePrecedence(@TempDir Path home) throws Exception {
        Path profile = home.resolve("FadedJavaLoader/profiles/default.json");
        Files.createDirectories(profile.getParent());
        var plugin = plugin(home.resolve("mods/Inactive/42/java/plugin.jar"), false);
        Files.writeString(profile, "{\"pluginSource\":\"both\",\"enabledPlugins\":[\"faded.test.plugin\"]}");
        assertTrue(resolver(home, FJLEnvironment.CLIENT, null).resolve(List.of(plugin)).get(plugin.getId()).enabled());
        Files.writeString(profile, "{\"pluginSource\":\"both\",\"enabledPlugins\":[\"faded.test.plugin\"],\"disabledPlugins\":[\"faded.test.plugin\"]}");
        assertFalse(resolver(home, FJLEnvironment.CLIENT, null).resolve(List.of(plugin)).get(plugin.getId()).enabled());
        var standalone = plugin(home.resolve("game/FadedJavaLoader/plugins/plugin.jar"), true);
        assertFalse(resolver(home, FJLEnvironment.CLIENT, null).resolve(List.of(standalone)).get(plugin.getId()).enabled());
    }

    @Test
    void profileOnlyNeverEnablesThroughModList(@TempDir Path home) throws Exception {
        Path profile = home.resolve("FadedJavaLoader/profiles/default.json");
        Files.createDirectories(profile.getParent());
        Files.writeString(profile, "{\"pluginSource\":\"profile\"}");
        var plugin = plugin(home.resolve("mods/Enabled/42/java/plugin.jar"), false);
        var resolver = resolver(home, FJLEnvironment.CLIENT, null);
        assertFalse(resolver.resolveForMods(List.of(plugin), java.util.Set.of("Enabled")).get(plugin.getId()).enabled());
    }

    @Test
    void serverDoesNotFallBackToMenuOrSaveWhenItsListIsEmpty(@TempDir Path home) throws Exception {
        Files.createDirectories(home.resolve("mods"));
        Files.writeString(home.resolve("mods/default.txt"), "mod = DisabledMod,\n");
        var plugin = plugin(home.resolve("mods/DisabledMod/42/java/plugin.jar"), false);
        assertFalse(resolver(home, FJLEnvironment.SERVER, null).resolve(List.of(plugin)).get(plugin.getId()).enabled());
    }

    @Test
    void declaredModIdDoesNotAlsoEnableByPluginIdOrFolder(@TempDir Path home) throws Exception {
        Path root = home.resolve("mods/SomeOtherMod");
        Files.createDirectories(root.resolve("42/java"));
        Files.writeString(root.resolve("42/mod.info"), "id=ActualOwner\n");
        var plugin = plugin(root.resolve("42/java/plugin.jar"), false);
        assertFalse(resolver(home, FJLEnvironment.CLIENT, null).resolveForMods(List.of(plugin),
                java.util.Set.of("SomeOtherMod", "faded.test.plugin")).get(plugin.getId()).enabled());
    }

    @Test
    void invalidProfileCannotSilentlyDiscardDisableOverrides(@TempDir Path home) throws Exception {
        Path profile = home.resolve("FadedJavaLoader/profiles/default.json");
        Files.createDirectories(profile.getParent());
        Files.writeString(profile, "{broken");
        assertThrows(IllegalStateException.class, () -> resolver(home, FJLEnvironment.CLIENT, null).resolve(List.of()));
    }

    private static EnabledModResolver resolver(Path home, FJLEnvironment environment, String serverName) {
        return new EnabledModResolver(FJLLoggerImpl.bootstrap(false), home.resolve("FadedJavaLoader/profiles"),
                home, "default", serverName, environment);
    }

    private static DiscoveredPlugin plugin(Path jar, boolean standalone) {
        PluginManifest manifest = new PluginManifest(
                1, "faded.test.plugin", "Test", FJLVersion.parse("1.0.0"), "", List.of(),
                PluginEnvironment.BOTH, FJLVersion.parse("0.1.0"), List.of("42.20.*"),
                Map.of("common", List.of("example.Plugin"), "client", List.of(), "server", List.of()),
                Map.of("common", List.of(), "client", List.of(), "server", List.of()),
                Map.of("fjl", ">=0.1.0"), Map.of(), List.of(), false, true);
        return new DiscoveredPlugin(jar, manifest, "abc", "test", standalone);
    }
}
