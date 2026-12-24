package com.fadedmods.fjl.core.runtime;

import com.fadedmods.fjl.api.runtime.FJLPluginStore;
import com.fadedmods.fjl.api.runtime.FJLWorldStore;

import java.io.DataInputStream;
import java.io.DataOutputStream;
import java.io.IOException;
import java.nio.channels.FileChannel;
import java.nio.file.Files;
import java.nio.file.LinkOption;
import java.nio.file.Path;
import java.nio.file.StandardCopyOption;
import java.nio.file.StandardOpenOption;
import java.security.MessageDigest;
import java.security.NoSuchAlgorithmException;
import java.util.Map;
import java.util.Objects;
import java.util.Optional;
import java.util.function.UnaryOperator;
import java.util.stream.IntStream;

public final class VersionedDataStore implements FJLWorldStore, FJLPluginStore {
    public static final int MAX_BYTES = 1024 * 1024;
    private static final int MAGIC = 0x464a4c31;
    private static final Object[] LOCKS = IntStream.range(0, 64).mapToObj(index -> new Object()).toArray();
    private final Path directory;
    private final Runnable checkAccess;

    private record Stored(int schema, byte[] data) {}

    public VersionedDataStore(Path directory, Runnable checkAccess) {
        this.directory = directory.toAbsolutePath().normalize();
        this.checkAccess = checkAccess;
    }

    private Path path(String key) throws IOException {
        if (key == null || !key.matches("[a-zA-Z0-9][a-zA-Z0-9_.-]{0,63}")) {
            throw new IllegalArgumentException("Invalid storage key");
        }
        for (Path path = directory; path != null; path = path.getParent()) {
            if (Files.isSymbolicLink(path)) throw new IOException("Symlink in storage path");
        }
        Files.createDirectories(directory);
        Path target = directory.resolve(key + ".fjl");
        if (Files.isSymbolicLink(target) || Files.isSymbolicLink(backupOf(target))) {
            throw new IOException("Symlink in storage entry");
        }
        return target;
    }

    @Override
    public synchronized Optional<byte[]> read(String key, int schema, Map<Integer, UnaryOperator<byte[]>> migrations) throws IOException {
        checkAccess.run();
        if (schema < 1) throw new IllegalArgumentException("Schema must be positive");
        Path file = path(key);
        Path backup = backupOf(file);
        if (!Files.exists(file) && !Files.exists(backup)) return Optional.empty();
        Stored stored;
        try {
            stored = decode(file);
        } catch (IOException corrupt) {
            if (!Files.isRegularFile(backup)) throw corrupt;
            try {
                stored = decode(backup);
            } catch (IOException fallback) {
                corrupt.addSuppressed(fallback);
                throw corrupt;
            }
        }
        requireSupportedSchema(stored, schema);
        byte[] data = stored.data;
        for (int version = stored.schema; version < schema; version++) {
            var migrate = migrations.get(version);
            if (migrate == null) throw new IOException("Missing migration from schema " + version);
            try {
                data = Objects.requireNonNull(migrate.apply(data.clone()));
                validate(data);
            } catch (RuntimeException failure) {
                throw new IOException("Migration failed at schema " + version, failure);
            }
        }
        // Migration is read-only until the consumer explicitly commits.
        return Optional.of(data.clone());
    }
    @Override
    public synchronized void write(String key, int schema, byte[] data) throws IOException {
        checkAccess.run();
        if (schema < 1) throw new IllegalArgumentException("Schema must be positive");
        byte[] snapshot = data.clone();
        validate(snapshot);
        Path file = path(key);
        withWriteLock(() -> {
            commit(file, schema, snapshot);
            return true;
        });
    }

    @Override
    public synchronized boolean importLegacy(String key, int schema, Path source) throws IOException {
        checkAccess.run();
        if (schema < 1) throw new IllegalArgumentException("Schema must be positive");
        Path file = path(key);
        return withWriteLock(() -> {
            if (Files.exists(file, LinkOption.NOFOLLOW_LINKS) || Files.exists(backupOf(file), LinkOption.NOFOLLOW_LINKS)) {
                return false;
            }
            if (!Files.isRegularFile(source, LinkOption.NOFOLLOW_LINKS)) {
                throw new IOException("Legacy source must be a regular file: " + source);
            }
            byte[] data;
            try (var input = Files.newInputStream(source, LinkOption.NOFOLLOW_LINKS)) {
                data = input.readNBytes(MAX_BYTES + 1);
            }
            validate(data);
            commit(file, schema, data);
            return true;
        });
    }

    private void commit(Path file, int schema, byte[] data) throws IOException {
        Path temporary = Files.createTempFile(directory, ".transaction-", ".tmp");
        try {
            try (var output = new DataOutputStream(Files.newOutputStream(temporary))) {
                output.writeInt(MAGIC);
                output.writeInt(schema);
                output.writeInt(data.length);
                output.write(digest(data));
                output.write(data);
            }
            try (var channel = FileChannel.open(temporary, StandardOpenOption.WRITE)) {
                channel.force(true);
            }
            Path backup = backupOf(file);
            if (Files.exists(file, LinkOption.NOFOLLOW_LINKS)) {
                Stored current;
                try {
                    current = decode(file);
                } catch (IOException corrupt) {
                    // Recovery must allow the next commit without overwriting the valid backup.
                    try {
                        requireSupportedSchema(decode(backup), schema);
                        current = null;
                    } catch (IOException noRecovery) {
                        corrupt.addSuppressed(noRecovery);
                        throw corrupt;
                    }
                }
                if (current != null) {
                    requireSupportedSchema(current, schema);
                    Path backupTemp = Files.createTempFile(directory, ".backup-", ".tmp");
                    try {
                        Files.copy(file, backupTemp, StandardCopyOption.REPLACE_EXISTING);
                        try (var channel = FileChannel.open(backupTemp, StandardOpenOption.WRITE)) {
                            channel.force(true);
                        }
                        move(backupTemp, backup);
                    } finally {
                        Files.deleteIfExists(backupTemp);
                    }
                }
            } else if (Files.exists(backup, LinkOption.NOFOLLOW_LINKS)) {
                requireSupportedSchema(decode(backup), schema);
            }
            move(temporary, file);
        } finally {
            Files.deleteIfExists(temporary);
        }
    }

    private boolean withWriteLock(WriteAction action) throws IOException {
        // Multiple contexts in one JVM and client/co-op JVMs can share a data directory.
        Path lockFile = directory.resolve(".write.lock");
        synchronized (LOCKS[Math.floorMod(lockFile.hashCode(), LOCKS.length)]) {
            try (var channel = FileChannel.open(lockFile, StandardOpenOption.CREATE,
                    StandardOpenOption.WRITE, LinkOption.NOFOLLOW_LINKS);
                 var lock = channel.lock()) {
                return action.run();
            }
        }
    }

    @FunctionalInterface
    private interface WriteAction {
        boolean run() throws IOException;
    }

    private static Path backupOf(Path file) {
        return file.resolveSibling(file.getFileName() + ".bak");
    }

    private static void requireSupportedSchema(Stored stored, int schema) throws IOException {
        if (stored.schema > schema) throw new IOException("Stored data uses newer schema " + stored.schema);
    }
    private static void move(Path source, Path destination) throws IOException {
        // If atomic replacement is unsupported, preserve the old data and report the limitation.
        Files.move(source, destination, StandardCopyOption.ATOMIC_MOVE, StandardCopyOption.REPLACE_EXISTING);
    }
    private static void validate(byte[] data) {
        if (data.length > MAX_BYTES) throw new IllegalArgumentException("Storage entry exceeds 1 MiB");
    }
    private static Stored decode(Path file) throws IOException {
        if (Files.size(file) > MAX_BYTES + 44L) throw new IOException("Oversized storage entry");
        try (var input = new DataInputStream(Files.newInputStream(file))) {
            if (input.readInt() != MAGIC) throw new IOException("Invalid storage entry");
            int schema = input.readInt();
            int size = input.readInt();
            if (schema < 1 || size < 0 || size > MAX_BYTES) throw new IOException("Invalid storage entry header");
            byte[] hash = input.readNBytes(32);
            byte[] data = input.readNBytes(size);
            if (data.length != size || input.read() != -1 || !MessageDigest.isEqual(hash, digest(data))) {
                throw new IOException("Storage entry checksum mismatch");
            }
            return new Stored(schema, data);
        }
    }
    static byte[] digest(byte[] data) {
        try {
            return MessageDigest.getInstance("SHA-256").digest(data);
        } catch (NoSuchAlgorithmException impossible) {
            throw new IllegalStateException(impossible);
        }
    }
}
