package com.fadedmods.fjl.api.event;

import com.fadedmods.fjl.api.PluginState;

/**
 * Published when a plugin changes state.
 */
public final class PluginStateEvent {

    private final String pluginId;
    private final PluginState previous;
    private final PluginState current;

    public PluginStateEvent(String pluginId, PluginState previous, PluginState current) {
        this.pluginId = pluginId;
        this.previous = previous;
        this.current = current;
    }

    public String getPluginId() {
        return pluginId;
    }

    public PluginState getPrevious() {
        return previous;
    }

    public PluginState getCurrent() {
        return current;
    }
}
