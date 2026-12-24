package com.fadedmods.fjl.installer.cmd;

import org.junit.jupiter.api.Test;
import org.junit.jupiter.api.io.TempDir;

import java.nio.file.Files;
import java.nio.file.Path;
import java.util.Map;

import static org.junit.jupiter.api.Assertions.*;

class BridgeUpgradeTest {
    @TempDir Path temp;

    @Test
    void currentUpgradeRetiresOfficialPredecessorsAndBacksThemUp() throws Exception {
        Path source = temp.resolve("release/FadedJavaLoaderBridge");
        Path home = temp.resolve("Custom Cache");
        Path target = home.resolve("mods/FadedJavaLoaderBridge");
        for (Path root : new Path[]{source, target}) {
            Files.createDirectories(root.resolve("42/java"));
            Files.writeString(root.resolve("42/mod.info"), "id=FadedJavaLoaderBridge\n");
        }
        Path current = Path.of("42/java/FadedStack-Coop-1.0.5.jar");
        Files.copy(Path.of("../example-hybrid-pz-mod/FadedJavaLoaderBridge").resolve(current), source.resolve(current));
        copyCoopFixture("1.0.1", target);
        copyCoopFixture("1.0.2", target);
        copyCoopFixture("1.0.3", target);
        copyCoopFixture("1.0.4", target);
        Files.writeString(target.resolve("local-notes.txt"), "custom");
        Map<String, String> opts = Map.of("bridge-dir", source.toString(), "zomboid-home", home.toString());
        CommandResult result = CommandResult.ok("repair", "test");
        BridgeUpgrade.updateExisting(opts, result);
        Path backup = Path.of(result.getFiles().stream().filter(f -> f.action().equals("backup"))
                .findFirst().orElseThrow().path());
        for (String version : new String[]{"1.0.1", "1.0.2", "1.0.3", "1.0.4"}) {
            Path old = Path.of("42/java/FadedStack-Coop-" + version + ".jar");
            assertFalse(Files.exists(target.resolve(old)));
            try (var fixture = getClass().getResourceAsStream("/bridge/" + old.getFileName())) {
                assertArrayEquals(fixture.readAllBytes(), Files.readAllBytes(backup.resolve(old)));
            }
        }
        assertEquals(-1, Files.mismatch(source.resolve(current), target.resolve(current)));
        assertEquals("custom", Files.readString(target.resolve("local-notes.txt")));
        CommandResult repeat = CommandResult.ok("repair", "test");
        BridgeUpgrade.updateExisting(opts, repeat);
        assertTrue(repeat.getFiles().isEmpty());
        // A customized predecessor is preserved even with a verified current replacement.
        Path custom = target.resolve("42/java/FadedStack-Coop-1.0.2.jar");
        Files.writeString(custom, "custom plugin");
        BridgeUpgrade.updateExisting(opts, CommandResult.ok("repair", "test"));
        assertEquals("custom plugin", Files.readString(custom));
    }

    @Test
    void unverifiedCurrentReplacementDoesNotRetireOfficialPredecessor() throws Exception {
        Path source = temp.resolve("release/FadedJavaLoaderBridge");
        Path home = temp.resolve("Custom Cache");
        Path target = home.resolve("mods/FadedJavaLoaderBridge");
        for (Path root : new Path[]{source, target}) {
            Files.createDirectories(root.resolve("42/java"));
            Files.writeString(root.resolve("42/mod.info"), "id=FadedJavaLoaderBridge\n");
        }
        Files.writeString(source.resolve("42/java/FadedStack-Coop-1.0.3.jar"), "custom replacement");
        copyCoopFixture("1.0.2", target);
        BridgeUpgrade.updateExisting(Map.of("bridge-dir", source.toString(), "zomboid-home", home.toString()),
                CommandResult.ok("repair", "test"));
        assertTrue(Files.exists(target.resolve("42/java/FadedStack-Coop-1.0.2.jar")));
    }

    @Test
    void upgradeRetiresOfficialOldCoopWithBackupAndKeepsCustomFiles() throws Exception {
        Path source = temp.resolve("release/FadedJavaLoaderBridge");
        Path home = temp.resolve("Custom Cache");
        Path target = home.resolve("mods/FadedJavaLoaderBridge");
        for (Path root : new Path[]{source, target}) {
            Files.createDirectories(root.resolve("42/java"));
            Files.writeString(root.resolve("42/mod.info"), "id=FadedJavaLoaderBridge\n");
        }
        copyCoopFixture("1.0.2", source);
        copyCoopFixture("1.0.1", target);
        Files.writeString(target.resolve("42/java/custom.jar"), "custom bytes");
        Map<String, String> opts = Map.of("bridge-dir", source.toString(), "zomboid-home", home.toString());
        CommandResult result = CommandResult.ok("install-client", "test");
        BridgeUpgrade.updateExisting(opts, result);
        assertFalse(Files.exists(target.resolve("42/java/FadedStack-Coop-1.0.1.jar")));
        assertEquals(-1, Files.mismatch(source.resolve("42/java/FadedStack-Coop-1.0.2.jar"),
                target.resolve("42/java/FadedStack-Coop-1.0.2.jar")));
        assertEquals("custom bytes", Files.readString(target.resolve("42/java/custom.jar")));
        Path backup = Path.of(result.getFiles().stream().filter(f -> f.action().equals("backup"))
                .findFirst().orElseThrow().path());
        try (var fixture = getClass().getResourceAsStream("/bridge/FadedStack-Coop-1.0.1.jar")) {
            assertArrayEquals(fixture.readAllBytes(), Files.readAllBytes(backup.resolve("42/java/FadedStack-Coop-1.0.1.jar")));
        }
        CommandResult repeat = CommandResult.ok("repair", "test");
        BridgeUpgrade.updateExisting(opts, repeat);
        assertTrue(repeat.getFiles().isEmpty());
        // Repair must also remove a leftover when all new files already match.
        copyCoopFixture("1.0.1", target);
        BridgeUpgrade.updateExisting(opts, CommandResult.ok("repair", "test"));
        assertFalse(Files.exists(target.resolve("42/java/FadedStack-Coop-1.0.1.jar")));
    }

    @Test
    void doesNotRetireCustomizedCoopOrAnOldCoopWithoutItsReplacement() throws Exception {
        Path source = temp.resolve("release/FadedJavaLoaderBridge");
        Path home = temp.resolve("Custom Cache");
        Path target = home.resolve("mods/FadedJavaLoaderBridge");
        for (Path root : new Path[]{source, target}) {
            Files.createDirectories(root.resolve("42/java"));
            Files.writeString(root.resolve("42/mod.info"), "id=FadedJavaLoaderBridge\n");
        }
        copyCoopFixture("1.0.1", target);
        Map<String, String> opts = Map.of("bridge-dir", source.toString(), "zomboid-home", home.toString());
        BridgeUpgrade.updateExisting(opts, CommandResult.ok("repair", "test"));
        Path oldCoop = target.resolve("42/java/FadedStack-Coop-1.0.1.jar");
        assertTrue(Files.exists(oldCoop));
        copyCoopFixture("1.0.2", source);
        Files.writeString(oldCoop, "customized plugin");
        BridgeUpgrade.updateExisting(opts, CommandResult.ok("repair", "test"));
        assertEquals("customized plugin", Files.readString(oldCoop));
    }

    private void copyCoopFixture(String version, Path bridge) throws Exception {
        String name = "FadedStack-Coop-" + version + ".jar";
        try (var fixture = getClass().getResourceAsStream("/bridge/" + name)) {
            assertNotNull(fixture);
            Files.copy(fixture, bridge.resolve("42/java/" + name));
        }
    }

    @Test
    void upgradeBacksUpExistingBridgeAndPreservesCustomFiles() throws Exception {
        Path source = temp.resolve("release/FadedJavaLoaderBridge");
        Path home = temp.resolve("Custom Cache");
        Path target = home.resolve("mods/FadedJavaLoaderBridge");
        Path script = Path.of("42/media/lua/shared/FJL.lua");
        for (Path root : new Path[]{source, target}) {
            Files.createDirectories(root.resolve(script).getParent());
            Files.writeString(root.resolve("42/mod.info"), "id=FadedJavaLoaderBridge\n");
        }
        Files.writeString(source.resolve(script), "new shared bridge");
        Files.writeString(target.resolve(script), "old shared bridge");
        Files.writeString(target.resolve("local-notes.txt"), "keep me");
        CommandResult first = CommandResult.ok("install-client", "test");
        Map<String, String> opts = Map.of("bridge-dir", source.toString(), "zomboid-home", home.toString());
        BridgeUpgrade.updateExisting(opts, first);
        assertEquals("new shared bridge", Files.readString(target.resolve(script)));
        assertEquals("keep me", Files.readString(target.resolve("local-notes.txt")));
        Path backup = Path.of(first.getFiles().stream().filter(f -> f.action().equals("backup"))
                .findFirst().orElseThrow().path());
        assertEquals("old shared bridge", Files.readString(backup.resolve(script)));
        CommandResult second = CommandResult.ok("repair", "test");
        BridgeUpgrade.updateExisting(opts, second);
        assertTrue(second.getFiles().isEmpty(), "matching bridge must not make another backup");
    }

    @Test
    void doesNotInstallOrEnableAnAbsentBridge() throws Exception {
        Path source = temp.resolve("release/FadedJavaLoaderBridge");
        Files.createDirectories(source.resolve("42"));
        Files.writeString(source.resolve("42/mod.info"), "id=FadedJavaLoaderBridge\n");
        Path home = temp.resolve("Custom Cache");
        CommandResult result = CommandResult.ok("install-client", "test");
        BridgeUpgrade.updateExisting(Map.of("bridge-dir", source.toString(), "zomboid-home", home.toString()), result);
        assertFalse(Files.exists(home));
        assertTrue(result.getDetails().get("bridgeUpgrade").toString().contains("No existing bridge"));
    }
}
