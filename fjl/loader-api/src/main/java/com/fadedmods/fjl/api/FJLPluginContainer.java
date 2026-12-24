package com.fadedmods.fjl.api;

import java.nio.file.Path;
import java.util.Optional;

/**
 * Metadata and runtime state for a loaded (or discovered) plugin.
 */
public interface FJLPluginContainer {

    String getId();

    String getName();

    FJLVersion getVersion();

    PluginEnvironment getEnvironment();

    Path getJarPath();

    String getSha256();

    boolean isTransforming();

    boolean isRequired();

    boolean isEnabled();

    PluginState getState();

    Optional<FJLPlugin> getInstance();

    ClassLoader getClassLoader();

    PluginManifest getManifest();
}
