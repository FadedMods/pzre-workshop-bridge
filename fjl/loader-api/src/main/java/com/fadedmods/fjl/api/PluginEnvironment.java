package com.fadedmods.fjl.api;

/**
 * Declared environment in a plugin manifest.
 */
public enum PluginEnvironment {
    CLIENT,
    SERVER,
    BOTH;

    public static PluginEnvironment parse(String value) {
        if (value == null || value.isBlank()) {
            throw new IllegalArgumentException("environment is required");
        }
        return PluginEnvironment.valueOf(value.trim().toUpperCase());
    }
}
