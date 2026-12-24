package com.fadedmods.fjl.transform;

import com.fadedmods.fjl.api.LaunchJarFingerprint;
import org.junit.jupiter.api.Test;
import org.junit.jupiter.api.condition.EnabledOnOs;
import org.junit.jupiter.api.condition.OS;
import org.junit.jupiter.api.io.TempDir;

import java.io.IOException;
import java.nio.file.Files;
import java.nio.file.Path;
import java.security.MessageDigest;
import java.util.HexFormat;

import static org.junit.jupiter.api.Assertions.*;

@EnabledOnOs(OS.WINDOWS)
class LaunchJarFingerprintTest {
    @TempDir Path temporary;

    @Test
    void sharesOnlyThePinnedGameJarUntilPremainEnds() throws Exception {
        Path jar = Files.writeString(temporary.resolve("projectzomboid.jar"), "first game jar");
        Path otherDir = Files.createDirectory(temporary.resolve("other"));
        Path other = Files.writeString(otherDir.resolve("projectzomboid.jar"), "second game jar");
        String expected = HexFormat.of().formatHex(MessageDigest.getInstance("SHA-256").digest(Files.readAllBytes(jar)));
        String property = "fjl.startup.sharedChecks";
        String previous = System.getProperty(property);
        try {
            System.clearProperty(property);
            LaunchJarFingerprint.begin();
            assertNull(LaunchJarFingerprint.tryHash(jar, LaunchJarFingerprint.MAX_GAME_JAR));
            LaunchJarFingerprint.end();

            System.setProperty(property, "true");
            LaunchJarFingerprint.begin();
            assertEquals(expected, LaunchJarFingerprint.tryHash(jar, LaunchJarFingerprint.MAX_GAME_JAR));
            assertEquals(expected, LaunchJarFingerprint.tryHash(jar.resolveSibling("PROJECTZOMBOID.JAR"), Files.size(jar)));
            assertNull(LaunchJarFingerprint.tryHash(other, LaunchJarFingerprint.MAX_GAME_JAR));
            assertNull(LaunchJarFingerprint.tryHash(jar, 1));
            assertThrows(IOException.class, () -> Files.writeString(jar, "replacement"));
        } finally {
            LaunchJarFingerprint.end();
            if (previous == null) System.clearProperty(property);
            else System.setProperty(property, previous);
        }
        assertNull(LaunchJarFingerprint.tryHash(jar, LaunchJarFingerprint.MAX_GAME_JAR));
        assertEquals(jar, Files.writeString(jar, "replacement"));
    }
}
