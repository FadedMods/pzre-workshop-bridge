package com.fadedmods.fjl.core.plugin;

import com.fadedmods.fjl.api.FJLPluginContainer;
import com.fadedmods.fjl.api.FJLPluginManager;
import com.fadedmods.fjl.api.PluginState;

import java.util.Collection;
import java.util.LinkedHashMap;
import java.util.Map;
import java.util.Optional;
import java.util.stream.Collectors;

public final class PluginManagerImpl implements FJLPluginManager {

    private final Map<String, PluginContainerImpl> plugins = new LinkedHashMap<>();

    public void add(PluginContainerImpl container) {
        plugins.put(container.getId(), container);
    }

    public PluginContainerImpl getInternal(String id) {
        return plugins.get(id);
    }

    public Collection<PluginContainerImpl> getInternalAll() {
        return plugins.values();
    }

    @Override
    public Optional<FJLPluginContainer> getPlugin(String id) {
        return Optional.ofNullable(plugins.get(id));
    }

    @Override
    public Collection<FJLPluginContainer> getPlugins() {
        return plugins.values().stream().map(c -> (FJLPluginContainer) c).collect(Collectors.toList());
    }

    @Override
    public Collection<FJLPluginContainer> getEnabledPlugins() {
        return plugins.values().stream()
                .filter(PluginContainerImpl::isEnabled)
                .filter(c -> c.getState() == PluginState.ENABLED
                        || c.getState() == PluginState.LOADED
                        || c.getState() == PluginState.GAME_READY)
                .map(c -> (FJLPluginContainer) c)
                .collect(Collectors.toList());
    }

    @Override
    public boolean isPluginLoaded(String id) {
        PluginContainerImpl c = plugins.get(id);
        if (c == null) {
            return false;
        }
        PluginState s = c.getState();
        return s == PluginState.LOADED || s == PluginState.ENABLED || s == PluginState.GAME_READY;
    }
}
