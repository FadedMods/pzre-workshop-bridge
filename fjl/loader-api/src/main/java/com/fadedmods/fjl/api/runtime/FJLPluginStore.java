package com.fadedmods.fjl.api.runtime;

import java.io.IOException;
import java.nio.file.Path;
import java.util.Map;
import java.util.Optional;
import java.util.function.UnaryOperator;

/** Versioned, per-plugin data independent of the game's Lua file API and world saves. */
public interface FJLPluginStore {
    /** Read the entry, applying migrations in memory from its stored schema to the requested schema. */
    Optional<byte[]> read(String key, int schema, Map<Integer, UnaryOperator<byte[]>> migrations) throws IOException;

    /** Atomically commit a value up to 1 MiB and keep the previous valid entry for recovery. */
    void write(String key, int schema, byte[] data) throws IOException;

    /**
     * Import a caller-selected legacy file as a new entry, retaining the source file.
     * Returns false when the key already has an entry or recovery copy.
     */
    boolean importLegacy(String key, int schema, Path source) throws IOException;
}
