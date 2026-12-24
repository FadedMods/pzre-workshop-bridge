package com.fadedmods.fjl.installer;

import com.fadedmods.fjl.api.FJLJvmOptions;
import com.fadedmods.fjl.installer.install.PzInstallDetector;
import com.fadedmods.fjl.installer.install.StartupPatcher;
import com.google.gson.JsonParser;
import org.junit.jupiter.api.Test;
import org.junit.jupiter.api.io.TempDir;
import java.nio.file.Files;
import java.nio.file.Path;
import java.util.List;
import static org.junit.jupiter.api.Assertions.*;

class AotStartupRepairTest {
    @TempDir Path temp;

    @Test void nativeLinuxClientWrapperUsesJsonWhileDirectJavaScriptStillGetsPatched() throws Exception {
        Path json = temp.resolve("ProjectZomboid64.json");
        Path nativeScript = temp.resolve("ProjectZomboid64.sh");
        Path directScript = temp.resolve("ProjectZomboid64Alternate.sh");
        String wrapper = "#!/bin/sh\nexec ./ProjectZomboid64\n";
        Files.writeString(json, "{\"vmArgs\":[\"-XX:AOTCache=pzopt/aot/pzopt.aot\"]}");
        Files.writeString(nativeScript, wrapper);
        Files.writeString(directScript, "#!/bin/sh\nexec java -Xmx6g zombie.Main\n");
        var detector = new PzInstallDetector();
        var selected = detector.selectClientLinux(detector.detect(temp));
        assertEquals(List.of(json), selected.startupJsonFiles());
        assertEquals(List.of(directScript), selected.startupShFiles());
        var patcher = new StartupPatcher(temp.resolve("backups"));
        Path agent = temp.resolve("FadedJavaLoader/FadedJavaLoader-Agent.jar");
        patcher.installAgent(selected, agent);
        assertEquals(wrapper, Files.readString(nativeScript));
        assertTrue(patcher.hasAgent(json, agent));
        assertTrue(patcher.hasAgent(directScript, agent));
    }

    @Test void repairsDeckCrashArgumentsAndPreservesMemoryOtherAgentAndOriginalBackup() throws Exception {
        Path json = temp.resolve("ProjectZomboid64.json");
        Path agent = temp.resolve("FadedJavaLoader/FadedJavaLoader-Agent.jar");
        String original = """
                {"vmArgs":["-javaagent:CapacityLimitBypass.jar","-Xmx6144m","-XX:+UseG1GC",
                "-XX:AOTCache=pzopt/aot/pzopt.aot","-XX:AOTMode=auto",
                "-Dpzopt.gc=g1","-XX:PerMethodTrapLimit=0"]}
                """;
        Files.writeString(json, original);
        var detection = detection(List.of(json), List.of(), List.of());
        var patcher = new StartupPatcher(temp.resolve("backups"));
        var result = patcher.installAgent(detection, agent).getFirst();
        var args = JsonParser.parseString(Files.readString(json)).getAsJsonObject().getAsJsonArray("vmArgs");
        var options = java.util.stream.StreamSupport.stream(args.spliterator(), false).map(e -> e.getAsString()).toList();
        assertTrue(options.containsAll(List.of("-javaagent:CapacityLimitBypass.jar", "-Xmx6144m", "-XX:+UseG1GC",
                "-Dpzopt.gc=g1", "-XX:PerMethodTrapLimit=0", FJLJvmOptions.AOT_DISABLED)));
        assertEquals(1, options.stream().filter(FJLJvmOptions::isAotOption).count());
        assertEquals(original, Files.readString(result.backup()));
        assertTrue(patcher.hasAgent(json, agent));
        assertEquals("skipped", patcher.installAgent(detection, agent).getFirst().action());
        // Optimizers can add a new cache after installation. Repair must notice it.
        Files.writeString(json, Files.readString(json).replace("\"vmArgs\": [", "\"vmArgs\": [\"-XX:AOTCache=pzopt/aot/new.aot\","));
        assertFalse(patcher.hasAgent(json, agent));
        assertEquals("modified", patcher.installAgent(detection, agent).getFirst().action());
        assertFalse(Files.readString(json).contains("new.aot"));
    }

    @Test void repairsQuotedWindowsAndPosixStartupOptionsIdempotently() throws Exception {
        Path bat = temp.resolve("ProjectZomboid64.bat");
        Path sh = temp.resolve("start-server.sh");
        Files.writeString(bat, "\"jre64\\bin\\java.exe\" -Xmx6g -XX:AOTCache=\"C:\\Cache With Spaces\\pzopt.aot\" -XX:AOTMode=on zombie.Main\r\n");
        Files.writeString(sh, "#!/bin/sh\nexec java '-XX:AOTCache=/cache with spaces/pzopt.aot' -XX:AOTCacheOutput=output.aot -Xmx6g zombie.Main\n");
        var patcher = new StartupPatcher(temp.resolve("backups"));
        var detection = detection(List.of(), List.of(bat), List.of(sh));
        Path agent = temp.resolve("FadedJavaLoader/FadedJavaLoader-Agent.jar");
        patcher.installAgent(detection, agent);
        for (Path file : List.of(bat, sh)) {
            String content = Files.readString(file);
            assertFalse(content.contains("AOTCache"), content);
            assertFalse(content.contains("AOTMode=on"), content);
            assertTrue(content.contains(FJLJvmOptions.AOT_DISABLED), content);
            assertTrue(content.contains("-Xmx6g"), content);
            assertTrue(patcher.hasAgent(file, agent));
        }
        assertTrue(patcher.installAgent(detection, agent).stream().allMatch(r -> r.action().equals("skipped")));
    }

    @Test void repairsMacJvmOptionsAndRestoresOriginalOnUninstall() throws Exception {
        Path plist = temp.resolve("Info.plist");
        String original = "<plist><dict><key>JVMOptions</key><array>"
                + "<string>-XX:AOTCache=/cache/pzopt.aot</string><string>-XX:AOTConfiguration=train.aotconfig</string>"
                + "<string>-Xmx6g</string></array></dict></plist>";
        Files.writeString(plist, original);
        var detection = new PzInstallDetector.Detection(true, PzInstallDetector.Kind.CLIENT_MACOS, temp,
                List.of(), List.of(), List.of(), List.of(plist), temp.resolve("projectzomboid.jar"), "test");
        var patcher = new StartupPatcher(temp.resolve("backups"));
        Path agent = temp.resolve("FadedJavaLoader/FadedJavaLoader-Agent.jar");
        patcher.installAgent(detection, agent);
        String content = Files.readString(plist);
        assertFalse(content.contains("AOTCache"));
        assertFalse(content.contains("AOTConfiguration"));
        assertTrue(content.contains(FJLJvmOptions.AOT_DISABLED));
        assertTrue(content.contains("-Xmx6g"));
        assertEquals("skipped", patcher.installAgent(detection, agent).getFirst().action());
        patcher.removeAgent(detection);
        assertEquals(original, Files.readString(plist));
    }

    private PzInstallDetector.Detection detection(List<Path> json, List<Path> bat, List<Path> sh) {
        return new PzInstallDetector.Detection(true, PzInstallDetector.Kind.CLIENT_LINUX, temp,
                json, bat, sh, List.of(), temp.resolve("projectzomboid.jar"), "test");
    }
}
