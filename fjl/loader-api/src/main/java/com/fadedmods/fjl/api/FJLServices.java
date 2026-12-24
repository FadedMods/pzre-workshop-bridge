package com.fadedmods.fjl.api;

import java.util.Optional;

/**
 * Simple service registry shared across plugins.
 * Services are not sandboxed; treat registrations as trusted code.
 */
public interface FJLServices {

    <T> void register(Class<T> type, T instance);

    <T> Optional<T> get(Class<T> type);

    <T> void unregister(Class<T> type);
}
