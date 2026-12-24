package com.fadedmods.fjl.api;

import java.util.Optional;
import java.util.Set;

/**
 * Key/value configuration for a plugin or the loader.
 */
public interface FJLConfig {

    Optional<String> getString(String key);

    String getString(String key, String defaultValue);

    boolean getBoolean(String key, boolean defaultValue);

    int getInt(String key, int defaultValue);

    void set(String key, String value);

    Set<String> keys();

    void save();
}
