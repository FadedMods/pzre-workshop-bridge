package com.fadedmods.fjl.installer;

import com.fadedmods.fjl.installer.install.PzInstallDetector;
import com.fadedmods.fjl.installer.install.StartupPatcher;
import com.google.gson.JsonArray;
import com.google.gson.JsonObject;
import org.junit.jupiter.api.Test;
import org.junit.jupiter.api.io.TempDir;

import java.nio.file.Files;
import java.nio.file.Path;
import java.util.List;

import static org.junit.jupiter.api.Assertions.*;

class ZombieBuddyStartupTakeoverTest {
    @TempDir Path temp;

    @Test
    void takesOverJsonAndKeepsUnrelatedAgentsWithRecoverableBackup() throws Exception {
        Path json = temp.resolve("ProjectZomboid64.json");
        Path agent = temp.resolve("FadedJavaLoader/FadedJavaLoader-Agent.jar");
        JsonArray args = new JsonArray();
        args.add("-Xmx8g");
        args.add("-javaagent:C:/Mods With Spaces/ZombieBuddy.jar=policy=deny-new");
        args.add("-agentlib:zbNative=verbosity=2");
        args.add("-agentpath:C:/Mods/zbNative.dll");
        args.add("-javaagent:C:/ZombieBuddy/OtherAgent.jar");
        args.add("-javaagent:OtherZombieBuddy.jar");
        args.add("-agentlib:zbNativeHelper");
        JsonObject root = new JsonObject();
        root.add("vmArgs", args);
        String original = root.toString();
        Files.writeString(json, original);
        var detection = detection(List.of(json), List.of(), List.of(), List.of());
        var patcher = new StartupPatcher(temp.resolve("backups"));
        var result = patcher.installAgent(detection, agent);
        String installed = Files.readString(json);
        assertFalse(installed.contains("policy=deny-new"));
        assertFalse(installed.contains("zbNative.dll"));
        assertFalse(installed.contains("verbosity=2"));
        assertTrue(installed.contains("OtherAgent.jar"));
        assertTrue(installed.contains("OtherZombieBuddy.jar"));
        assertTrue(installed.contains("zbNativeHelper"));
        assertTrue(installed.contains("-Xmx8g"));
        assertEquals(original, Files.readString(result.getFirst().backup()));
        assertTrue(patcher.hasAgent(json, agent));
        assertEquals("skipped", patcher.installAgent(detection, agent).getFirst().action());
        patcher.removeAgent(detection);
        assertEquals(original, Files.readString(json));
    }

    @Test
    void repairRemovesNewZombieBuddyArgumentEvenWhenFjlIsAlreadyPresent() throws Exception {
        Path json = temp.resolve("ProjectZomboid64.json");
        Path agent = temp.resolve("FadedJavaLoader/FadedJavaLoader-Agent.jar");
        Files.writeString(json, "{\"vmArgs\":[]}");
        var detection = detection(List.of(json), List.of(), List.of(), List.of());
        var patcher = new StartupPatcher(temp.resolve("backups"));
        patcher.installAgent(detection, agent);
        String installed = Files.readString(json);
        Files.writeString(json, installed.replace("\"vmArgs\": [", "\"vmArgs\": [\"-agentlib:zbNative\","));
        assertFalse(patcher.hasAgent(json, agent));
        assertEquals("modified", patcher.installAgent(detection, agent).getFirst().action());
        assertFalse(Files.readString(json).contains("zbNative"));
        assertTrue(patcher.hasAgent(json, agent));
    }

    @Test
    void removesQuotedScriptArgumentsAndPreservesOptionsAndOtherAgents() throws Exception {
        Path bat = temp.resolve("ProjectZomboid64.bat");
        Path sh = temp.resolve("start-server.sh");
        String batOriginal = "SET _JAVA_OPTIONS=-agentlib:zbNative=verbosity=2 -Xmx8g\r\n"
                + "\"jre64\\bin\\java.exe\" -javaagent:\"C:\\Mods With Spaces\\ZombieBuddy.jar\"=policy=deny-new "
                + "-javaagent:OtherAgent.jar zombie.Main\r\n";
        String shOriginal = "#!/bin/sh\nexec java '-javaagent:/mods with spaces/ZombieBuddy.jar=verbosity=1' "
                + "-javaagent:OtherAgent.jar -Xmx8g zombie.Main\n";
        Files.writeString(bat, batOriginal);
        Files.writeString(sh, shOriginal);
        var detection = detection(List.of(), List.of(bat), List.of(sh), List.of());
        var patcher = new StartupPatcher(temp.resolve("backups"));
        Path agent = temp.resolve("FadedJavaLoader/FadedJavaLoader-Agent.jar");
        patcher.installAgent(detection, agent);
        for (Path script : List.of(bat, sh)) {
            String patched = Files.readString(script);
            assertFalse(patched.contains("ZombieBuddy.jar"), patched);
            assertFalse(patched.contains("zbNative"), patched);
            assertFalse(patched.contains("policy=deny-new"), patched);
            assertTrue(patched.contains("OtherAgent.jar"), patched);
            assertTrue(patched.contains("-Xmx8g"), patched);
        }
        patcher.removeAgent(detection);
        assertEquals(batOriginal, Files.readString(bat));
        assertEquals(shOriginal, Files.readString(sh));
    }

    @Test
    void macPlistTakeoverIsBackedUpAndRollbackRestoresAllStartupFiles() throws Exception {
        Path plist = temp.resolve("Info.plist");
        String original = "<plist><dict><key>JVMOptions</key><array>"
                + "<string>-javaagent:/Mods/ZombieBuddy.jar</string><string>-Xmx8g</string>"
                + "</array></dict></plist>";
        Files.writeString(plist, original);
        var detection = detection(List.of(), List.of(), List.of(), List.of(plist));
        var patcher = new StartupPatcher(temp.resolve("backups"));
        var results = patcher.installAgent(detection, temp.resolve("FadedJavaLoader/FadedJavaLoader-Agent.jar"));
        assertFalse(Files.readString(plist).contains("ZombieBuddy.jar"));
        assertTrue(Files.readString(plist).contains("-Xmx8g"));
        assertNull(StartupPatcher.rollback(results));
        assertEquals(original, Files.readString(plist));
    }

    private PzInstallDetector.Detection detection(List<Path> json, List<Path> bat, List<Path> sh, List<Path> plist) {
        return new PzInstallDetector.Detection(true, PzInstallDetector.Kind.CLIENT_WINDOWS,
                temp, json, bat, sh, plist, temp.resolve("projectzomboid.jar"), "test");
    }
}
