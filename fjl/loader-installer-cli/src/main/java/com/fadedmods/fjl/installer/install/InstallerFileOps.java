package com.fadedmods.fjl.installer.install;

import java.io.IOException;
import java.nio.file.AccessDeniedException;
import java.nio.file.AtomicMoveNotSupportedException;
import java.nio.file.Files;
import java.nio.file.Path;
import java.nio.file.StandardCopyOption;
import java.time.Duration;
import java.util.Locale;
import java.util.concurrent.TimeUnit;

/** Small transactional filesystem operations used by installer commands. */
public final class InstallerFileOps {

    private static final Duration REPLACEMENT_TIMEOUT = Duration.ofSeconds(10);

    private InstallerFileOps() {
    }

    public static void copyAtomically(Path source, Path destination) throws IOException {
        copyAtomically(source, destination, REPLACEMENT_TIMEOUT);
    }

    static void copyAtomically(Path source, Path destination, Duration replacementTimeout) throws IOException {
        Files.createDirectories(destination.getParent());
        Path temp = Files.createTempFile(destination.getParent(), destination.getFileName().toString(), ".fjl-tmp");
        IOException failure = null;
        try {
            Files.copy(source, temp, StandardCopyOption.REPLACE_EXISTING);
            replaceWithRetry(temp, destination, replacementTimeout);
        } catch (IOException e) {
            failure = e;
            throw e;
        } finally {
            try {
                Files.deleteIfExists(temp);
            } catch (IOException cleanupFailure) {
                if (failure != null) {
                    failure.addSuppressed(cleanupFailure);
                } else {
                    throw cleanupFailure;
                }
            }
        }
    }

    private static void replaceWithRetry(Path temp, Path destination, Duration timeout) throws IOException {
        boolean windows = System.getProperty("os.name", "").toLowerCase(Locale.ROOT).startsWith("windows");
        long started = System.nanoTime();
        long timeoutNanos = timeout.toNanos();
        long delayMillis = 50;
        boolean atomic = true;
        while (true) {
            try {
                if (atomic) {
                    Files.move(temp, destination, StandardCopyOption.ATOMIC_MOVE, StandardCopyOption.REPLACE_EXISTING);
                } else {
                    Files.move(temp, destination, StandardCopyOption.REPLACE_EXISTING);
                }
                return;
            } catch (AtomicMoveNotSupportedException e) {
                atomic = false;
            } catch (AccessDeniedException e) {
                long remaining = timeoutNanos - (System.nanoTime() - started);
                if (!windows || remaining <= 0) {
                    if (windows) {
                        throw new IOException("Cannot replace " + destination
                                + "; Windows still denies access. Close Project Zomboid and retry once file syncing finishes.", e);
                    }
                    throw e;
                }
                // Windows scanners and sync clients can briefly withhold delete sharing on a
                // newly staged or installed file. Retry the rename without deleting the old file.
                try {
                    TimeUnit.NANOSECONDS.sleep(Math.min(TimeUnit.MILLISECONDS.toNanos(delayMillis), remaining));
                } catch (InterruptedException interrupted) {
                    Thread.currentThread().interrupt();
                    throw new IOException("Interrupted while waiting to replace " + destination, e);
                }
                delayMillis = Math.min(delayMillis * 2, 500);
            }
        }
    }
}
