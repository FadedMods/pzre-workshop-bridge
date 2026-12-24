package com.fadedmods.fjl.api;

import java.util.Collection;
import java.util.Optional;

public interface FJLPluginManager {

    Optional<FJLPluginContainer> getPlugin(String id);

    Collection<FJLPluginContainer> getPlugins();

    Collection<FJLPluginContainer> getEnabledPlugins();

    boolean isPluginLoaded(String id);
}
