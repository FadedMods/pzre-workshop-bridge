package com.fadedmods.fjl.installer.install;

import com.sun.nio.file.ExtendedOpenOption;
import org.junit.jupiter.api.Test;
import org.junit.jupiter.api.condition.EnabledOnOs;
import org.junit.jupiter.api.condition.OS;
import org.junit.jupiter.api.io.TempDir;

import java.io.IOException;
import java.nio.channels.FileChannel;
import java.nio.file.Files;
import java.nio.file.Path;
import java.nio.file.StandardOpenOption;
import java.time.Duration;
import java.util.concurrent.Executors;
import java.util.concurrent.TimeUnit;

import static org.junit.jupiter.api.Assertions.assertEquals;
import static org.junit.jupiter.api.Assertions.assertFalse;
import static org.junit.jupiter.api.Assertions.assertThrows;
import static org.junit.jupiter.api.Assertions.assertTrue;

@EnabledOnOs(OS.WINDOWS)
class InstallerFileOpsTest {
    @TempDir
    Path temp;

    @Test
    void upgradeWaitsForTransientWindowsDeleteSharingLock() throws Exception {
        Path source = Files.writeString(temp.resolve("new-agent.jar"), "new release");
        Path destination = Files.writeString(temp.resolve("installed-agent.jar"), "installed release");
        try (FileChannel lock = FileChannel.open(destination, StandardOpenOption.READ, ExtendedOpenOption.NOSHARE_DELETE);
             var worker = Executors.newSingleThreadExecutor()) {
            var upgrade = worker.submit(() -> {
                InstallerFileOps.copyAtomically(source, destination);
                return null;
            });
            Thread.sleep(250);
            assertFalse(upgrade.isDone(), "The replacement must wait while Windows denies delete sharing");
            assertEquals("installed release", Files.readString(destination));
            lock.close();
            upgrade.get(5, TimeUnit.SECONDS);
        }
        assertEquals("new release", Files.readString(destination));
        assertNoStagedFiles();
    }

    @Test
    void sustainedWindowsLockPreservesInstalledFileAndCleansStaging() throws Exception {
        Path source = Files.writeString(temp.resolve("new-agent.jar"), "new release");
        Path destination = Files.writeString(temp.resolve("installed-agent.jar"), "installed release");
        try (FileChannel lock = FileChannel.open(destination, StandardOpenOption.READ, ExtendedOpenOption.NOSHARE_DELETE)) {
            IOException failure = assertThrows(IOException.class, () -> InstallerFileOps.copyAtomically(
                    source, destination, Duration.ofMillis(150)));
            assertTrue(failure.getMessage().contains("Windows still denies access"), failure.toString());
            assertEquals("installed release", Files.readString(destination));
        }
        assertEquals("new release", Files.readString(source));
        assertNoStagedFiles();
    }

    private void assertNoStagedFiles() throws IOException {
        try (var files = Files.list(temp)) {
            assertFalse(files.anyMatch(path -> path.getFileName().toString().endsWith(".fjl-tmp")));
        }
    }
}
