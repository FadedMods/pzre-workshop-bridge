package com.fadedmods.fjl.api.runtime;

import java.nio.file.Path;
import java.time.Duration;
import java.util.List;
import java.util.Map;
import java.util.function.BiConsumer;
import java.util.function.Consumer;
import java.util.function.Function;
import java.util.function.Predicate;
import java.util.function.Supplier;

/** Optional services. Acquiring a service installs no tick hook; owners explicitly request work. */
public interface FJLRuntime {
    enum ValueType { STRING, NUMBER, BOOLEAN }
    interface Registration extends AutoCloseable { @Override void close(); }
    interface Recording extends AutoCloseable {
        Path destination();
        @Override void close();
    }
    interface Owner extends AutoCloseable {
        String id();
        /** Bounded FIFO on the game thread. Returns false when full. Call first from the game thread. */
        boolean submit(Runnable task);
        /** Supplier must use immutable snapshots, never live game objects. Completion runs on the game thread. */
        <T> boolean compute(Supplier<T> work, Consumer<T> completion);
        Registration on(String gameEvent, Consumer<List<Object>> callback);
        Registration export(String name, List<ValueType> arguments, Function<List<Object>, Object> function);
        <T> FJLSpatialIndex<T> spatialIndex(int cellSize, int capacity);
        FJLWorldStore worldStore(String worldKey);
        FJLChannel channel(String name, int schemaVersion, Map<String, ValueType> fields,
                           Predicate<Object> authorizePeer, BiConsumer<Object, Map<String, Object>> receiver);
        @Override void close();
    }
    Owner owner(String pluginId);
    boolean hasCapability(String name);
    Map<String, Object> status();
    /** Explicit opt-in; file size and duration are bounded. JFR is not initialized until requested. */
    Recording record(Duration duration, long maxBytes);
}
