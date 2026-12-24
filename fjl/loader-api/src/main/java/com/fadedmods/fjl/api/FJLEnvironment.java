package com.fadedmods.fjl.api;

/**
 * Runtime side detected by the loader.
 */
public enum FJLEnvironment {
    CLIENT,
    SERVER,
    UNKNOWN;

    public boolean isClient() {
        return this == CLIENT;
    }

    public boolean isServer() {
        return this == SERVER;
    }

    /**
     * Whether a plugin declaring the given environment may load here.
     */
    public boolean allows(PluginEnvironment pluginEnvironment) {
        if (this == UNKNOWN) {
            return pluginEnvironment == PluginEnvironment.BOTH;
        }
        if (pluginEnvironment == PluginEnvironment.BOTH) {
            return true;
        }
        if (pluginEnvironment == PluginEnvironment.CLIENT) {
            return this == CLIENT;
        }
        if (pluginEnvironment == PluginEnvironment.SERVER) {
            return this == SERVER;
        }
        return false;
    }
}
