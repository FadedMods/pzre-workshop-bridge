package com.fadedmods.fjl.core.plugin;

import com.fadedmods.fjl.api.FJLConfig;
import com.fadedmods.fjl.api.FJLContext;
import com.fadedmods.fjl.api.FJLEnvironment;
import com.fadedmods.fjl.api.FJLEventBus;
import com.fadedmods.fjl.api.FJLGameBuild;
import com.fadedmods.fjl.api.FJLLogger;
import com.fadedmods.fjl.api.FJLPaths;
import com.fadedmods.fjl.api.FJLPluginContainer;
import com.fadedmods.fjl.api.FJLPluginManager;
import com.fadedmods.fjl.api.FJLServices;
import com.fadedmods.fjl.api.FJLVersion;
import com.fadedmods.fjl.api.runtime.FJLPluginStore;
import com.fadedmods.fjl.core.runtime.VersionedDataStore;

public final class PluginContextImpl implements FJLContext {

    private final FJLPluginContainer container;
    private final FJLPluginManager pluginManager;
    private final FJLEnvironment environment;
    private final FJLLogger logger;
    private final FJLEventBus eventBus;
    private final FJLPaths paths;
    private final FJLConfig config;
    private final FJLServices services;
    private final FJLVersion loaderVersion;
    private final FJLGameBuild gameBuild;
    private final FJLPluginStore pluginStore;
    private final boolean safeMode;
    private final boolean debug;

    public PluginContextImpl(
            FJLPluginContainer container,
            FJLPluginManager pluginManager,
            FJLEnvironment environment,
            FJLLogger logger,
            FJLEventBus eventBus,
            FJLPaths paths,
            FJLConfig config,
            FJLServices services,
            FJLVersion loaderVersion,
            FJLGameBuild gameBuild,
            boolean safeMode,
            boolean debug
    ) {
        this.container = container;
        this.pluginManager = pluginManager;
        this.environment = environment;
        this.logger = logger;
        this.eventBus = eventBus;
        this.paths = paths;
        this.config = config;
        this.services = services;
        this.loaderVersion = loaderVersion;
        this.gameBuild = gameBuild;
        this.pluginStore = new VersionedDataStore(paths.getPluginDataDir(container.getId()).resolve("fjl-store"), () -> {});
        this.safeMode = safeMode;
        this.debug = debug;
    }

    @Override
    public FJLPluginContainer getContainer() {
        return container;
    }

    @Override
    public FJLPluginManager getPluginManager() {
        return pluginManager;
    }

    @Override
    public FJLEnvironment getEnvironment() {
        return environment;
    }

    @Override
    public FJLLogger getLogger() {
        return logger;
    }

    @Override
    public FJLEventBus getEventBus() {
        return eventBus;
    }

    @Override
    public FJLPaths getPaths() {
        return paths;
    }

    @Override
    public FJLConfig getConfig() {
        return config;
    }

    @Override
    public FJLServices getServices() {
        return services;
    }

    @Override
    public FJLPluginStore getPluginStore() {
        return pluginStore;
    }

    @Override
    public FJLVersion getLoaderVersion() {
        return loaderVersion;
    }

    @Override
    public FJLGameBuild getGameBuild() {
        return gameBuild;
    }

    @Override
    public boolean isSafeMode() {
        return safeMode;
    }

    @Override
    public boolean isDebug() {
        return debug;
    }
}
