package com.fadedmods.fjl.installer;

import com.fadedmods.fjl.api.LoaderConstants;
import com.fadedmods.fjl.installer.cmd.CommandResult;
import com.fadedmods.fjl.installer.cmd.DiagnosticsCommand;
import com.fadedmods.fjl.installer.cmd.InstallClientCommand;
import com.fadedmods.fjl.installer.cmd.InstallPluginCommand;
import com.fadedmods.fjl.installer.cmd.InstallServerCommand;
import com.fadedmods.fjl.installer.cmd.RepairCommand;
import com.fadedmods.fjl.installer.cmd.UninstallCommand;
import com.fadedmods.fjl.installer.cmd.VerifyCommand;
import org.junit.jupiter.api.Test;
import org.junit.jupiter.api.io.TempDir;

import java.io.IOException;
import java.nio.charset.StandardCharsets;
import java.nio.file.Files;
import java.nio.file.Path;
import java.util.Map;
import java.util.jar.JarOutputStream;
import java.util.zip.ZipEntry;

import static org.junit.jupiter.api.Assertions.assertEquals;
import static org.junit.jupiter.api.Assertions.assertFalse;
import static org.junit.jupiter.api.Assertions.assertThrows;
import static org.junit.jupiter.api.Assertions.assertTrue;

class InstallerIdempotencyTest {

    @TempDir
    Path temp;

    @Test
    void diagnosticsHonorsConfiguredZomboidHome() throws Exception {
        Path zomboidHome = temp.resolve("Custom Zomboid Home");
        Path diagnostics = zomboidHome.resolve("FadedJavaLoader/diagnostics/fjl-diagnostics.json");
        Files.createDirectories(diagnostics.getParent());
        Files.writeString(diagnostics, "{}", StandardCharsets.UTF_8);
        String previous = System.getProperty(LoaderConstants.PROP_ZOMBOID_HOME);
        try {
            System.setProperty(LoaderConstants.PROP_ZOMBOID_HOME, zomboidHome.toString());
            CommandResult result = new DiagnosticsCommand().execute(Map.of());
            assertEquals(0, result.getCode(), result.getMessage());
            assertEquals(diagnostics.toAbsolutePath().normalize().toString(),
                    result.getDetails().get("diagnosticsPath"));
        } finally {
            if (previous == null) {
                System.clearProperty(LoaderConstants.PROP_ZOMBOID_HOME);
            } else {
                System.setProperty(LoaderConstants.PROP_ZOMBOID_HOME, previous);
            }
        }
    }

    @Test
    void installVerifyUninstallRestoresJson() throws Exception {
        Path game = temp.resolve("ProjectZomboid");
        Files.createDirectories(game);
        Path json = game.resolve("ProjectZomboid64.json");
        String original = """
                {
                  "mainClass": "zombie/gameStates/MainScreenState",
                  "classpath": [".", "projectzomboid.jar"],
                  "vmArgs": [
                    "-Xmx3072m",
                    "-Dzomboid.steam=1"
                  ]
                }
                """;
        Files.writeString(json, original, StandardCharsets.UTF_8);
        Files.writeString(game.resolve("projectzomboid.jar"), "fake");
        Files.writeString(game.resolve("ProjectZomboid64.bat"),
                "\"jre64\\bin\\java.exe\" -cp projectzomboid.jar zombie.gameStates.MainScreenState\r\n");

        Path agent = temp.resolve("FadedJavaLoader-Agent.jar");
        try (JarOutputStream jos = new JarOutputStream(Files.newOutputStream(agent))) {
            jos.putNextEntry(new ZipEntry("META-INF/MANIFEST.MF"));
            jos.write("Premain-Class: com.fadedmods.fjl.agent.FJLAgent\n".getBytes(StandardCharsets.UTF_8));
            jos.closeEntry();
        }

        Map<String, String> opts = Map.of(
                "game-dir", game.toString(),
                "agent-jar", agent.toString(),
                "native-dll", createNative(temp.resolve("FadedJavaLoader-Native.dll")).toString()
        );
        CommandResult install1 = new InstallClientCommand().execute(opts);
        assertEquals(0, install1.getCode(), install1.getMessage());
        String afterInstall = Files.readString(json, StandardCharsets.UTF_8);
        assertTrue(afterInstall.contains("-agentpath:"));
        assertTrue(afterInstall.contains("FadedJavaLoader"));

        CommandResult install2 = new InstallClientCommand().execute(opts);
        assertEquals(0, install2.getCode());
        String afterSecond = Files.readString(json, StandardCharsets.UTF_8);
        int count = afterSecond.split("-agentpath:", -1).length - 1;
        assertEquals(1, count, "javaagent must appear exactly once");

        CommandResult verify = new VerifyCommand().execute(Map.of("game-dir", game.toString()));
        assertEquals(0, verify.getCode(), verify.getMessage());

        CommandResult uninstall = new UninstallCommand().execute(Map.of("game-dir", game.toString()));
        assertEquals(0, uninstall.getCode(), uninstall.getMessage());
        String restored = Files.readString(json, StandardCharsets.UTF_8);
        assertFalse(restored.contains("FadedJavaLoader"), "uninstall should remove agent: " + restored);
        // Byte-for-byte restore when backup exists
        assertTrue(restored.contains("mainClass"));
        assertTrue(restored.contains("-Xmx3072m"));
        assertEquals(original, restored, "JSON startup file must restore byte-for-byte");

        String restoredBat = Files.readString(game.resolve("ProjectZomboid64.bat"), StandardCharsets.UTF_8);
        assertEquals("\"jre64\\bin\\java.exe\" -cp projectzomboid.jar zombie.gameStates.MainScreenState\r\n",
                restoredBat, "BAT startup file must restore byte-for-byte");
    }

    @Test
    void rejectsInvalidTarget() throws Exception {
        Path empty = temp.resolve("empty");
        Files.createDirectories(empty);
        CommandResult r = new InstallClientCommand().execute(Map.of(
                "game-dir", empty.toString(),
                "agent-jar", temp.resolve("nope.jar").toString()
        ));
        assertEquals(FJLInstallerMain.EXIT_INVALID_TARGET, r.getCode());
    }

    @Test
    void pathsWithSpaces() throws Exception {
        Path game = temp.resolve("Project Zomboid Game");
        Files.createDirectories(game);
        Files.writeString(game.resolve("ProjectZomboid64.json"), """
                {"mainClass":"zombie/gameStates/MainScreenState","classpath":["."],"vmArgs":["-Dfjl.debug=true","-Xms2g","-Xmx8g"]}
                """);
        Files.writeString(game.resolve("ProjectZomboid64.bat"),
                "\"jre64\\bin\\java.exe\" -cp projectzomboid.jar client.Main\r\n");
        Files.writeString(game.resolve("projectzomboid.jar"), "x");
        Path agent = temp.resolve("agent space").resolve(LoaderConstants.AGENT_JAR_NAME);
        Files.createDirectories(agent.getParent());
        try (JarOutputStream jos = new JarOutputStream(Files.newOutputStream(agent))) {
            jos.putNextEntry(new ZipEntry("a.txt"));
            jos.write("a".getBytes());
            jos.closeEntry();
        }
        CommandResult r = new InstallClientCommand().execute(Map.of(
                "game-dir", game.toString(),
                "agent-jar", agent.toString(),
                "native-dll", createNative(temp.resolve("native spaces").resolve(LoaderConstants.NATIVE_AGENT_DLL_NAME)).toString()
        ));
        assertEquals(0, r.getCode(), r.getMessage());
        String json = Files.readString(game.resolve("ProjectZomboid64.json"));
        String expectedNative = game.resolve("FadedJavaLoader/FadedJavaLoader-Native.dll")
                .toAbsolutePath().normalize().toString().replace('\\', '/');
        assertTrue(json.contains("-agentpath:" + expectedNative), json);
        assertTrue(json.contains("\"-Dfjl.debug=true\""), json);
        assertTrue(json.contains("\"-Xms2g\""), json);
        assertTrue(json.contains("\"-Xmx8g\""), json);
        assertFalse(json.contains("\\u003d"), json);
        assertEquals(0, new VerifyCommand().execute(Map.of("game-dir", game.toString())).getCode());
        String bat = Files.readString(game.resolve("ProjectZomboid64.bat"));
        assertTrue(bat.contains("-javaagent:\"") && bat.contains("Project Zomboid Game\\FadedJavaLoader"), bat);
    }

    @Test
    void installRecoversStructurallyTruncatedLauncherJson() throws Exception {
        Path game = temp.resolve("truncated-json-game");
        Files.createDirectories(game);
        Path json = game.resolve("ProjectZomboid64.json");
        Files.writeString(json, """
                {
                  "mainClass": "zombie/gameStates/MainScreenState",
                  "vmArgs": [
                    "-Xms2g",
                    "-Xmx8g",
                """);
        Files.writeString(game.resolve("projectzomboid.jar"), "x");

        CommandResult result = new InstallClientCommand().execute(Map.of(
                "game-dir", game.toString(),
                "agent-jar", createAgent(temp.resolve("truncated-agent.jar")).toString(),
                "native-dll", createNative(temp.resolve("truncated-native.dll")).toString()));

        assertEquals(0, result.getCode(), result.getMessage());
        String repaired = Files.readString(json);
        assertTrue(repaired.contains("\"-Xms2g\""), repaired);
        assertTrue(repaired.contains("\"-Xmx8g\""), repaired);
        assertTrue(repaired.contains("-agentpath:"), repaired);
        try (var backups = Files.list(game.resolve("FadedJavaLoader/backups"))) {
            assertTrue(backups.anyMatch(path -> path.getFileName().toString().contains(".fjl-corrupt-")));
        }
    }

    @Test
    void installDoesNotGuessHowToRepairTruncatedJsonString() throws Exception {
        Path game = temp.resolve("unsafe-truncated-json-game");
        Files.createDirectories(game);
        Path json = game.resolve("ProjectZomboid64.json");
        String malformed = "{\"vmArgs\":[\"-Xmx8g";
        Files.writeString(json, malformed);
        Files.writeString(game.resolve("projectzomboid.jar"), "x");

        IOException failure = assertThrows(IOException.class, () ->
                new InstallClientCommand().execute(Map.of(
                        "game-dir", game.toString(),
                        "agent-jar", createAgent(temp.resolve("unsafe-agent.jar")).toString(),
                        "native-dll", createNative(temp.resolve("unsafe-native.dll")).toString())));

        assertTrue(failure.getMessage().contains("Steam Verify"), failure.getMessage());
        assertEquals(malformed, Files.readString(json));
    }

    @Test
    void failedPatchRollsBackEarlierStartupFiles() throws Exception {
        Path game = temp.resolve("rollback-game");
        Files.createDirectories(game);
        String originalJson = "{\"vmArgs\":[\"-Xmx1g\"]}\n";
        Files.writeString(game.resolve("ProjectZomboid64.json"), originalJson);
        Files.writeString(game.resolve("ProjectZomboid64.bat"), "REM no java invocation\r\n");
        Files.writeString(game.resolve("projectzomboid.jar"), "x");
        Path agent = createAgent(temp.resolve("rollback-agent.jar"));
        Path nativeDll = createNative(temp.resolve("rollback-native.dll"));

        assertThrows(Exception.class, () -> new InstallClientCommand().execute(Map.of(
                "game-dir", game.toString(), "agent-jar", agent.toString(), "native-dll", nativeDll.toString())));
        assertEquals(originalJson, Files.readString(game.resolve("ProjectZomboid64.json")));
        assertFalse(Files.exists(game.resolve("FadedJavaLoader").resolve(LoaderConstants.AGENT_JAR_NAME)));
    }

    @Test
    void serverInstallPatchesOnlyServerStartup() throws Exception {
        Path game = temp.resolve("combined-game");
        Files.createDirectories(game);
        String clientJson = "{\"vmArgs\":[\"-Xmx1g\"]}\n";
        String clientBat = "\"jre64\\bin\\java.exe\" client.Main\r\n";
        String serverBat = "\"jre64\\bin\\java.exe\" zombie.network.GameServer\r\n";
        Files.writeString(game.resolve("ProjectZomboid64.json"), clientJson);
        Files.writeString(game.resolve("ProjectZomboid64.bat"), clientBat);
        Files.writeString(game.resolve("ProjectZomboidServer.bat"), serverBat);
        Files.writeString(game.resolve("projectzomboid.jar"), "x");
        Path agent = createAgent(temp.resolve("server-agent.jar"));

        CommandResult result = new InstallServerCommand(InstallServerCommand.Platform.WINDOWS).execute(Map.of(
                "server-dir", game.toString(), "agent-jar", agent.toString()));
        assertEquals(0, result.getCode());
        assertEquals(clientJson, Files.readString(game.resolve("ProjectZomboid64.json")));
        assertEquals(clientBat, Files.readString(game.resolve("ProjectZomboid64.bat")));
        assertTrue(Files.readString(game.resolve("ProjectZomboidServer.bat")).contains("-javaagent:"));
    }

    @Test
    void reinstallRepairsStaleAgentPathWithoutDuplication() throws Exception {
        Path game = temp.resolve("stale-path-game");
        Files.createDirectories(game);
        Path json = game.resolve("ProjectZomboid64.json");
        Files.writeString(json, "{\"vmArgs\":[\"-javaagent:C:/old/FadedJavaLoader-Agent.jar\"]}\n");
        Files.writeString(game.resolve("projectzomboid.jar"), "x");
        Path agent = createAgent(temp.resolve("fresh-agent.jar"));

        CommandResult result = new InstallClientCommand().execute(Map.of(
                "game-dir", game.toString(), "agent-jar", agent.toString(),
                "native-dll", createNative(temp.resolve("fresh-native.dll")).toString()));
        assertEquals(0, result.getCode());
        String patched = Files.readString(json);
        assertFalse(patched.contains("C:/old/"));
        assertEquals(1, patched.split("-agentpath:", -1).length - 1);
        String expectedNative = game.resolve("FadedJavaLoader/FadedJavaLoader-Native.dll")
                .toAbsolutePath().normalize().toString().replace('\\', '/');
        assertTrue(patched.contains("-agentpath:" + expectedNative), patched);
    }

    @Test
    void repairUpgradesRelativeWindowsAgentPathToCwdIndependentAbsolutePath() throws Exception {
        Path game = temp.resolve("repair-relative-windows-client");
        Path loaderDir = game.resolve(LoaderConstants.LOADER_DIR_NAME);
        Files.createDirectories(loaderDir);
        Path json = game.resolve("ProjectZomboid64.json");
        Files.writeString(json, """
                {"mainClass":"zombie/gameStates/MainScreenState","vmArgs":["-Xmx8g","-javaagent:FadedJavaLoader/FadedJavaLoader-Agent.jar"]}
                """);
        Files.writeString(game.resolve("projectzomboid.jar"), "x");
        createAgent(loaderDir.resolve(LoaderConstants.AGENT_JAR_NAME));
        createNative(loaderDir.resolve(LoaderConstants.NATIVE_AGENT_DLL_NAME));
        Files.writeString(loaderDir.resolve("install-kind.txt"), "CLIENT_WINDOWS\n");

        CommandResult result = new RepairCommand().execute(Map.of("game-dir", game.toString()));
        assertEquals(0, result.getCode(), result.getMessage());

        String repaired = Files.readString(json);
        String expectedNative = loaderDir.resolve(LoaderConstants.NATIVE_AGENT_DLL_NAME)
                .toAbsolutePath().normalize().toString().replace('\\', '/');
        assertTrue(repaired.contains("-agentpath:" + expectedNative), repaired);
        assertTrue(repaired.contains("\"-Xmx8g\""), repaired);
        assertEquals(1, repaired.split("-agentpath:", -1).length - 1);
    }

    @Test
    void installPluginUsesGameRootStandaloneDirectory() throws Exception {
        Path game = temp.resolve("plugin-game");
        Files.createDirectories(game.resolve("FadedJavaLoader"));
        Files.writeString(game.resolve("projectzomboid.jar"), "x");
        Files.writeString(game.resolve("ProjectZomboid64.json"), "{\"vmArgs\":[]}");
        Files.writeString(game.resolve("FadedJavaLoader").resolve(LoaderConstants.AGENT_JAR_NAME), "agent");
        Path plugin = createPlugin(temp.resolve("plugin.jar"));

        CommandResult result = new InstallPluginCommand().execute(Map.of(
                "package", plugin.toString(), "game-dir", game.toString()));
        assertEquals(0, result.getCode(), result.getMessage());
        assertTrue(Files.isRegularFile(game.resolve("FadedJavaLoader/plugins/faded-test-plugin.jar")));
    }

    @Test
    void linuxServerInstallQuotesSpacesAndRestoresScript() throws Exception {
        Path server = temp.resolve("Linux Server");
        Files.createDirectories(server);
        Path script = server.resolve("start-server.sh");
        String original = "#!/bin/sh\nexec ./jre64/bin/java -cp projectzomboid.jar zombie.network.GameServer\n";
        Files.writeString(script, original);
        Files.writeString(server.resolve("projectzomboid.jar"), "x");
        Path agent = createAgent(temp.resolve("linux-agent.jar"));

        CommandResult install = new InstallServerCommand(InstallServerCommand.Platform.LINUX).execute(Map.of(
                "server-dir", server.toString(), "agent-jar", agent.toString()));
        assertEquals(0, install.getCode());
        String patched = Files.readString(script);
        assertTrue(patched.contains("\"-javaagent:"), patched);
        assertTrue(patched.contains("Linux Server"), patched);
        assertEquals(0, new VerifyCommand().execute(Map.of("server-dir", server.toString())).getCode());

        assertEquals(0, new UninstallCommand().execute(Map.of("server-dir", server.toString())).getCode());
        assertEquals(original, Files.readString(script));
    }

    @Test
    void linuxSteamClientPatchesClientLauncherAndIgnoresBundledServerHelper() throws Exception {
        Path game = temp.resolve("Project Zomboid/projectzomboid");
        Files.createDirectories(game);
        Path clientScript = game.resolve("projectzomboid.sh");
        Path serverHelper = game.resolve("start-server.sh");
        String originalClient = "#!/bin/sh\nexec java -cp projectzomboid.jar zombie.gameStates.MainScreenState \"$@\"\n";
        String originalServer = "#!/bin/sh\nLD_PRELOAD=libjsig.so ./ProjectZomboid64 \"$@\"\n";
        Files.writeString(clientScript, originalClient);
        Files.writeString(serverHelper, originalServer);
        Files.writeString(game.resolve("projectzomboid.jar"), "x");
        Path agent = createAgent(temp.resolve("Linux Client Agent.jar"));

        CommandResult install = new InstallClientCommand().executeLinux(Map.of(
                "game-dir", game.toString(), "agent-jar", agent.toString()));
        assertEquals(0, install.getCode(), install.getMessage());
        String patchedClient = Files.readString(clientScript);
        assertTrue(patchedClient.contains("\"-javaagent:"), patchedClient);
        assertTrue(patchedClient.contains("Project Zomboid"), patchedClient);
        assertEquals(originalServer, Files.readString(serverHelper));
        assertEquals("CLIENT_LINUX\n", Files.readString(game.resolve("FadedJavaLoader/install-kind.txt")));
        assertEquals(0, new VerifyCommand().execute(Map.of("game-dir", game.toString())).getCode());

        assertEquals(0, new UninstallCommand().execute(Map.of("game-dir", game.toString())).getCode());
        assertEquals(originalClient, Files.readString(clientScript));
        assertEquals(originalServer, Files.readString(serverHelper));
    }

    @Test
    void steamDeckOuterSteamFolderWorksForInstallVerifyAndUninstall() throws Exception {
        Path outer = temp.resolve("SD Card/steamapps/common/ProjectZomboid");
        Path game = outer.resolve("projectzomboid");
        Files.createDirectories(game);
        Files.writeString(game.resolve("projectzomboid.jar"), "fixture");
        Path json = game.resolve("ProjectZomboid64.json");
        String original = "{\"mainClass\":\"zombie/gameStates/MainScreenState\",\"vmArgs\":[\"-Xmx3g\"]}\n";
        Files.writeString(json, original);
        Path agent = createAgent(temp.resolve("deck-agent.jar"));
        var options = Map.of("game-dir", outer.toString(), "agent-jar", agent.toString());
        CommandResult install = new InstallClientCommand().executeLinux(options);
        assertEquals(0, install.getCode(), install.getMessage());
        assertTrue(Files.isRegularFile(game.resolve("FadedJavaLoader/FadedJavaLoader-Agent.jar")));
        assertFalse(Files.exists(outer.resolve("FadedJavaLoader")));
        assertEquals(0, new VerifyCommand().execute(options).getCode());
        assertEquals(0, new UninstallCommand().execute(options).getCode());
        assertEquals(original, Files.readString(json));
    }

    @Test
    void linuxNativeLauncherPatchesJsonInsteadOfShellScript() throws Exception {
        Path server = temp.resolve("Stock Linux Server");
        Files.createDirectories(server);
        Path json = server.resolve("ProjectZomboid64.json");
        String originalJson = "{\"mainClass\":\"zombie/network/GameServer\",\"vmArgs\":[\"-Xms2g\",\"-Xmx8g\"]}\n";
        String originalScript = "#!/bin/sh\nexport LD_LIBRARY_PATH=./linux64:./natives\n"
                + "export LD_PRELOAD=./jre64/lib/libjsig.so\nexec ./ProjectZomboid64 \"$@\"\n";
        Files.writeString(json, originalJson);
        Files.writeString(server.resolve("start-server.sh"), originalScript);
        Path agent = createAgent(temp.resolve("linux-native-agent.jar"));

        CommandResult install = new InstallServerCommand(InstallServerCommand.Platform.LINUX).execute(Map.of(
                "server-dir", server.toString(), "agent-jar", agent.toString()));
        assertEquals(0, install.getCode(), install.getMessage());
        String patchedJson = Files.readString(json);
        assertTrue(patchedJson.contains("-javaagent:FadedJavaLoader/FadedJavaLoader-Agent.jar"), patchedJson);
        assertTrue(patchedJson.contains("\"-Xms2g\""), patchedJson);
        assertTrue(patchedJson.contains("\"-Xmx8g\""), patchedJson);
        assertEquals(originalScript, Files.readString(server.resolve("start-server.sh")));
        assertEquals(0, new VerifyCommand().execute(Map.of("server-dir", server.toString())).getCode());

        assertEquals(0, new UninstallCommand().execute(Map.of("server-dir", server.toString())).getCode());
        assertEquals(originalJson, Files.readString(json));
    }

    @Test
    void hostedServerCommandPatchesJsonWithoutEditableShellScript() throws Exception {
        Path server = temp.resolve("Hosted Linux Server");
        Files.createDirectories(server);
        Path json = server.resolve("ProjectZomboid64.json");
        Files.writeString(json, "{\"mainClass\":\"zombie/network/GameServer\",\"vmArgs\":[\"-Xmx4g\"]}\n");
        Path agent = createAgent(temp.resolve("hosted-agent.jar"));

        CommandResult install = InstallServerCommand.hostedLinux().execute(Map.of(
                "server-dir", server.toString(), "agent-jar", agent.toString()));
        assertEquals(0, install.getCode(), install.getMessage());
        assertEquals("install-server-hosted", install.getCommand());
        assertEquals("HOSTED_JSON", install.getDetails().get("launcher"));
        assertTrue(Files.readString(json).contains("-javaagent:FadedJavaLoader/FadedJavaLoader-Agent.jar"));
    }

    @Test
    void macClientInstallIsIdempotentAndRestoresInfoPlist() throws Exception {
        Path game = temp.resolve("Project Zomboid Mac");
        Path app = game.resolve("Project Zomboid.app");
        Path contents = app.resolve("Contents");
        Files.createDirectories(contents.resolve("MacOS"));
        Files.createDirectories(contents.resolve("Java"));
        Files.writeString(contents.resolve("MacOS/JavaAppLauncher"), "launcher");
        Files.writeString(contents.resolve("Java/projectzomboid.jar"), "fake");
        Path plist = contents.resolve("Info.plist");
        String original = """
                <?xml version="1.0" encoding="UTF-8"?>
                <!DOCTYPE plist PUBLIC "-//Apple//DTD PLIST 1.0//EN"
                  "http://www.apple.com/DTDs/PropertyList-1.0.dtd">
                <plist version="1.0">
                <dict>
                    <key>CFBundleName</key>
                    <string>Project Zomboid</string>
                    <key>Java</key>
                    <dict>
                        <key>JVMOptions</key>
                        <array>
                            <string>-Xmx4096m</string>
                            <string>-Dzomboid.steam=1</string>
                        </array>
                    </dict>
                </dict>
                </plist>
                """;
        Files.writeString(plist, original, StandardCharsets.UTF_8);
        Path agent = createAgent(temp.resolve("mac-agent.jar"));
        Map<String, String> opts = Map.of("game-dir", app.toString(), "agent-jar", agent.toString());

        CommandResult first = new InstallClientCommand().executeMacOS(opts);
        assertEquals(0, first.getCode(), first.getMessage());
        assertEquals("macOS", first.getDetails().get("platform"));
        String installed = Files.readString(plist);
        assertTrue(installed.contains("-javaagent:"), installed);
        assertTrue(installed.contains("Project Zomboid Mac/FadedJavaLoader"), installed);

        CommandResult second = new InstallClientCommand().executeMacOS(opts);
        assertEquals(0, second.getCode(), second.getMessage());
        assertEquals(1, Files.readString(plist).split("-javaagent:", -1).length - 1);
        assertEquals("CLIENT_MACOS", Files.readString(game.resolve("FadedJavaLoader/install-kind.txt")).trim());
        assertEquals(0, new VerifyCommand().execute(Map.of("game-dir", game.toString())).getCode());

        CommandResult uninstall = new UninstallCommand().execute(Map.of("game-dir", game.toString()));
        assertEquals(0, uninstall.getCode(), uninstall.getMessage());
        assertEquals(original, Files.readString(plist), "Info.plist must restore byte-for-byte");
    }

    @Test
    void macClientRejectsAppWithoutJvmOptions() throws Exception {
        Path game = temp.resolve("Broken Mac Game");
        Path contents = game.resolve("Project Zomboid.app/Contents");
        Files.createDirectories(contents.resolve("MacOS"));
        Files.writeString(contents.resolve("MacOS/JavaAppLauncher"), "launcher");
        Path plist = contents.resolve("Info.plist");
        String original = "<?xml version=\"1.0\"?><plist><dict><key>Java</key><dict/></dict></plist>";
        Files.writeString(plist, original);
        Path agent = createAgent(temp.resolve("broken-mac-agent.jar"));

        assertThrows(Exception.class, () -> new InstallClientCommand().executeMacOS(Map.of(
                "game-dir", game.toString(), "agent-jar", agent.toString())));
        assertEquals(original, Files.readString(plist));
        assertFalse(Files.exists(game.resolve("FadedJavaLoader").resolve(LoaderConstants.AGENT_JAR_NAME)));
    }

    private static Path createAgent(Path agent) throws Exception {
        try (JarOutputStream jos = new JarOutputStream(Files.newOutputStream(agent))) {
            jos.putNextEntry(new ZipEntry("META-INF/MANIFEST.MF"));
            jos.write("Premain-Class: com.fadedmods.fjl.agent.FJLAgent\n".getBytes(StandardCharsets.UTF_8));
            jos.closeEntry();
        }
        return agent;
    }

    private static Path createNative(Path nativeDll) throws Exception {
        Files.createDirectories(nativeDll.getParent());
        Files.write(nativeDll, new byte[]{'M', 'Z', 0, 0});
        return nativeDll;
    }

    private static Path createPlugin(Path plugin) throws Exception {
        String manifest = """
                {
                  "schemaVersion":1,"id":"faded.test.plugin","name":"Test","version":"1.0.0",
                  "description":"test","authors":["Test"],"environment":"BOTH",
                  "minimumLoaderVersion":"0.1.0","supportedPZBuilds":["42.20.*"],
                  "entrypoints":{"common":["example.Plugin"],"client":[],"server":[]},
                  "mixinConfigs":{"common":[],"client":[],"server":[]},
                  "depends":{"fjl":">=0.1.0"},"optionalDepends":{},"conflicts":[],
                  "transforming":false,"required":true
                }
                """;
        try (JarOutputStream jos = new JarOutputStream(Files.newOutputStream(plugin))) {
            jos.putNextEntry(new ZipEntry("META-INF/faded-java-mod.json"));
            jos.write(manifest.getBytes(StandardCharsets.UTF_8));
            jos.closeEntry();
        }
        return plugin;
    }
}
