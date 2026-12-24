package com.fadedmods.fjl.api;

import java.util.function.Consumer;

/**
 * Simple typed event bus shared across plugins and the loader.
 */
public interface FJLEventBus {

    <T> void subscribe(Class<T> eventType, Consumer<T> listener);

    <T> void unsubscribe(Class<T> eventType, Consumer<T> listener);

    <T> void publish(T event);

    /**
     * Removes every listener registered by the calling plugin's classloader.
     * Used during experimental non-transforming reload.
     */
    void unregisterAll(ClassLoader owner);
}
