package com.fadedmods.fjl.api;

import com.fadedmods.fjl.api.game.FJLGameCompatibility;
import com.fadedmods.fjl.api.runtime.FJLPluginStore;

/**
 * Runtime context provided to a plugin during {@link FJLPlugin#onLoad}.
 */
public interface FJLContext {

    FJLPluginContainer getContainer();

    FJLPluginManager getPluginManager();

    FJLEnvironment getEnvironment();

    FJLLogger getLogger();

    FJLEventBus getEventBus();

    FJLPaths getPaths();

    FJLConfig getConfig();

    FJLServices getServices();

    /** Build-independent game operations available in this loader context. */
    default FJLGameCompatibility getGameCompatibility() {
        return getServices().get(FJLGameCompatibility.class)
                .orElseThrow(() -> new IllegalStateException("FJL game compatibility service unavailable"));
    }

    /** Storage scoped to this plugin ID across supported game versions. */
    default FJLPluginStore getPluginStore() {
        throw new UnsupportedOperationException("FJL plugin storage unavailable in this context");
    }

    /** Lazily creates opt-in services. Existing plugins acquire no new hooks or background work. */
    default com.fadedmods.fjl.api.runtime.FJLRuntime.Owner getRuntime() {
        return getServices().get(com.fadedmods.fjl.api.runtime.FJLRuntime.class)
                .orElseThrow(() -> new IllegalStateException("FJL runtime services unavailable"))
                .owner(getContainer().getId());
    }

    FJLVersion getLoaderVersion();

    FJLGameBuild getGameBuild();

    boolean isSafeMode();

    boolean isDebug();
}
