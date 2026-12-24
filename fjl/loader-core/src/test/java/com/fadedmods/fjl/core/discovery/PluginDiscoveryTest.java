package com.fadedmods.fjl.core.discovery;

import com.fadedmods.fjl.core.log.FJLLoggerImpl;
import org.junit.jupiter.api.Test;
import org.junit.jupiter.api.io.TempDir;

import java.nio.charset.StandardCharsets;
import java.nio.file.Files;
import java.nio.file.Path;
import java.util.List;
import java.util.jar.JarEntry;
import java.util.jar.JarOutputStream;

import static org.junit.jupiter.api.Assertions.assertEquals;
import static org.junit.jupiter.api.Assertions.assertTrue;

class PluginDiscoveryTest {

    @Test
    void rejectsEveryJarWithDuplicatePluginId(@TempDir Path temp) throws Exception {
        Path plugins = temp.resolve("plugins");
        Files.createDirectories(plugins);
        createPlugin(plugins.resolve("a.jar"));
        createPlugin(plugins.resolve("b.jar"));

        List<DiscoveredPlugin> discovered = new PluginDiscovery(FJLLoggerImpl.bootstrap(false))
                .discover(temp.resolve("missing-mods"), plugins, List.of());
        assertTrue(discovered.isEmpty(), "neither ambiguous plugin copy may load");
    }

    @Test
    void discoversHybridPluginInStandardSteamWorkshopLayout(@TempDir Path temp) throws Exception {
        Path gameRoot = temp.resolve("steamapps/common/ProjectZomboid");
        Path plugin = temp.resolve("steamapps/workshop/content/108600/123456789/mods/HybridMod/42/java/plugin.jar");
        Files.createDirectories(gameRoot);
        Files.createDirectories(plugin.getParent());
        createPlugin(plugin);

        List<DiscoveredPlugin> discovered = new PluginDiscovery(FJLLoggerImpl.bootstrap(false)).discover(
                temp.resolve("Zomboid/mods"), temp.resolve("standalone"), List.of(), gameRoot, List.of());

        assertEquals(1, discovered.size());
        assertEquals(plugin, discovered.getFirst().getJarPath());
        assertTrue(discovered.getFirst().getSource().startsWith("workshop42:123456789/HybridMod"));
    }

    @Test
    void coalescesByteIdenticalHybridPluginsAcrossVariantFolders(@TempDir Path temp) throws Exception {
        Path mods = temp.resolve("Zomboid/mods");
        Path main = mods.resolve("CommonSenseReborn/42/java/plugin.jar");
        Path test = mods.resolve("Common Sense Reborn (Test)/42/java/plugin.jar");
        Files.createDirectories(main.getParent());
        Files.createDirectories(test.getParent());
        createPlugin(main);
        Files.copy(main, test);

        List<DiscoveredPlugin> discovered = new PluginDiscovery(FJLLoggerImpl.bootstrap(false))
                .discover(mods, temp.resolve("standalone"), List.of());

        assertEquals(1, discovered.size());
        assertEquals(2, discovered.getFirst().getEquivalentJarPaths().size());
    }

    @Test
    void ignoresInstallerBackupModFolders(@TempDir Path temp) throws Exception {
        Path mods = temp.resolve("Zomboid/mods");
        Path backup = mods.resolve("MyOnlyFriend.backup-20260823-083840/42/java/plugin.jar");
        Files.createDirectories(backup.getParent());
        createPlugin(backup);

        List<DiscoveredPlugin> discovered = new PluginDiscovery(FJLLoggerImpl.bootstrap(false))
                .discover(mods, temp.resolve("standalone"), List.of());

        assertTrue(discovered.isEmpty());
    }

    @Test
    void ignoresServerSyncBackupModFolders(@TempDir Path temp) throws Exception {
        Path mods = temp.resolve("Zomboid/mods");
        Path backup = mods.resolve("CommonSenseRebornTest.fjl-backup-20260828-061635/42/java/plugin.jar");
        Files.createDirectories(backup.getParent());
        createPlugin(backup);

        List<DiscoveredPlugin> discovered = new PluginDiscovery(FJLLoggerImpl.bootstrap(false))
                .discover(mods, temp.resolve("standalone"), List.of());

        assertTrue(discovered.isEmpty());
    }

    private static void createPlugin(Path jar) throws Exception {
        String manifest = """
                {
                  "schemaVersion":1,"id":"faded.duplicate","name":"Duplicate","version":"1.0.0",
                  "description":"test","authors":["Test"],"environment":"BOTH",
                  "minimumLoaderVersion":"0.1.0","supportedPZBuilds":["42.20.*"],
                  "entrypoints":{"common":["example.Plugin"],"client":[],"server":[]},
                  "mixinConfigs":{"common":[],"client":[],"server":[]},
                  "depends":{"fjl":">=0.1.0"},"optionalDepends":{},"conflicts":[],
                  "transforming":false,"required":true
                }
                """;
        try (JarOutputStream output = new JarOutputStream(Files.newOutputStream(jar))) {
            output.putNextEntry(new JarEntry("META-INF/faded-java-mod.json"));
            output.write(manifest.getBytes(StandardCharsets.UTF_8));
            output.closeEntry();
        }
    }
}
