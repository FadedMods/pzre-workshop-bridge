package com.fadedmods.fjl.api;

import java.nio.file.Path;

/**
 * Well-known filesystem locations used by the loader and plugins.
 */
public interface FJLPaths {

    /** Game install root (contains projectzomboid.jar / ProjectZomboid64.json). */
    Path getGameRoot();

    /** User Zomboid home (typically %USERPROFILE%/Zomboid). */
    Path getZomboidHome();

    /** FadedJavaLoader directory under Zomboid home. */
    Path getLoaderHome();

    /** Loader logs directory. */
    Path getLogsDir();

    /** Loader config directory. */
    Path getConfigDir();

    /** Loader-managed plugin profiles. */
    Path getProfilesDir();

    /** Diagnostics output directory. */
    Path getDiagnosticsDir();

    /** Always-enabled standalone plugins: &lt;GameRoot&gt;/FadedJavaLoader/plugins */
    Path getStandalonePluginsDir();

    /** Per-plugin data directory under loader home. */
    Path getPluginDataDir(String pluginId);

    /** User mods directory: &lt;ZomboidHome&gt;/mods */
    Path getModsDir();
}
