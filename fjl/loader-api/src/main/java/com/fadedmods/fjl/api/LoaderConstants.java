package com.fadedmods.fjl.api;

/**
 * Shared constants for Faded's Java Loader.
 */
public final class LoaderConstants {

    public static final String PRODUCT_NAME = "Faded's Java Loader";
    public static final String SHORT_NAME = "FJL";
    public static final String VERSION = "0.6.19";
    public static final String PACKAGE_ROOT = "com.fadedmods.fjl";
    public static final String API_PACKAGE = "com.fadedmods.fjl.api";
    public static final String AGENT_JAR_NAME = "FadedJavaLoader-Agent.jar";
    public static final String NATIVE_AGENT_DLL_NAME = "FadedJavaLoader-Native.dll";
    public static final String LOADER_DIR_NAME = "FadedJavaLoader";
    public static final String MANIFEST_PATH = "META-INF/faded-java-mod.json";
    public static final String FJL_DEPENDENCY_ID = "fjl";

    public static final String PROP_SAFE_MODE = "fjl.safeMode";
    public static final String PROP_DEBUG = "fjl.debug";
    public static final String PROP_ZOMBOID_HOME = "fjl.zomboidHome";
    public static final String PROP_GAME_ROOT = "fjl.gameRoot";
    public static final String PROP_SERVER_NAME = "fjl.serverName";
    public static final String PROP_PROFILE = "fjl.profile";
    public static final String PROP_PLUGIN_DIRS = "fjl.pluginDirs";
    public static final String PROP_WORKSHOP_DIRS = "fjl.workshopDirs";
    public static final String PROP_EXPORT_TRANSFORMED = "fjl.exportTransformed";
    public static final String PROP_STALE_PAYLOAD_GUARD = "fjl.stalePayloadGuard";

    public static final String ENV_SAFE_MODE = "FJL_SAFE_MODE";
    public static final String ENV_ZOMBOID_HOME = "FJL_ZOMBOID_HOME";
    public static final String ENV_GAME_ROOT = "FJL_GAME_ROOT";
    public static final String ENV_PZ_GAME_DIR = "PZ_GAME_DIR";
    public static final String ENV_PROFILE = "FJL_PROFILE";
    public static final String ENV_DEBUG = "FJL_DEBUG";
    public static final String ENV_WORKSHOP_DIRS = "FJL_WORKSHOP_DIRS";
    public static final String ENV_STALE_PAYLOAD_GUARD = "FJL_STALE_PAYLOAD_GUARD";

    private LoaderConstants() {
    }
}
