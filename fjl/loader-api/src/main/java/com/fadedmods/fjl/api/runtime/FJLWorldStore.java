package com.fadedmods.fjl.api.runtime;

import java.io.IOException;
import java.util.Map;
import java.util.Optional;
import java.util.function.UnaryOperator;

/** Explicit synchronous sidecar transactions. Commit at a consumer-owned save boundary, never per tick. */
public interface FJLWorldStore {
    Optional<byte[]> read(String key, int schema, Map<Integer, UnaryOperator<byte[]>> migrations) throws IOException;
    void write(String key, int schema, byte[] data) throws IOException;
}
