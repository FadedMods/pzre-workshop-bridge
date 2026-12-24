package com.fadedmods.fjl.core.plugin;

import com.fadedmods.fjl.api.FJLPlugin;
import com.fadedmods.fjl.api.FJLPluginContainer;
import com.fadedmods.fjl.api.FJLVersion;
import com.fadedmods.fjl.api.PluginEnvironment;
import com.fadedmods.fjl.api.PluginManifest;
import com.fadedmods.fjl.api.PluginState;
import com.fadedmods.fjl.core.classloading.PluginClassLoader;
import com.fadedmods.fjl.core.discovery.DiscoveredPlugin;

import java.nio.file.Path;
import java.util.ArrayList;
import java.util.List;
import java.util.Optional;
import java.util.concurrent.atomic.AtomicReference;

public final class PluginContainerImpl implements FJLPluginContainer {

    private final DiscoveredPlugin discovered;
    private final AtomicReference<PluginState> state = new AtomicReference<>(PluginState.DISCOVERED);
    private final List<FJLPlugin> instances = new ArrayList<>();
    private volatile PluginClassLoader classLoader;
    private volatile boolean enabledFlag = true;
    private volatile String skipReason;

    public PluginContainerImpl(DiscoveredPlugin discovered) {
        this.discovered = discovered;
    }

    public DiscoveredPlugin getDiscovered() {
        return discovered;
    }

    public void setClassLoader(PluginClassLoader classLoader) {
        this.classLoader = classLoader;
    }

    public void setInstance(FJLPlugin instance) {
        synchronized (instances) {
            instances.clear();
            if (instance != null) {
                instances.add(instance);
            }
        }
    }

    public void addInstance(FJLPlugin instance) {
        synchronized (instances) {
            instances.add(instance);
        }
    }

    public List<FJLPlugin> getInstances() {
        synchronized (instances) {
            return List.copyOf(instances);
        }
    }

    public void setState(PluginState state) {
        this.state.set(state);
    }

    public void setEnabledFlag(boolean enabled) {
        this.enabledFlag = enabled;
    }

    public void setSkipReason(String skipReason) {
        this.skipReason = skipReason;
    }

    public String getSkipReason() {
        return skipReason;
    }

    @Override
    public String getId() {
        return discovered.getId();
    }

    @Override
    public String getName() {
        return discovered.getManifest().getName();
    }

    @Override
    public FJLVersion getVersion() {
        return discovered.getManifest().getVersion();
    }

    @Override
    public PluginEnvironment getEnvironment() {
        return discovered.getManifest().getEnvironment();
    }

    @Override
    public Path getJarPath() {
        return discovered.getJarPath();
    }

    @Override
    public String getSha256() {
        return discovered.getSha256();
    }

    @Override
    public boolean isTransforming() {
        return discovered.getManifest().isTransforming();
    }

    @Override
    public boolean isRequired() {
        return discovered.getManifest().isRequired();
    }

    @Override
    public boolean isEnabled() {
        return enabledFlag && state.get() != PluginState.SKIPPED && state.get() != PluginState.FAILED;
    }

    @Override
    public PluginState getState() {
        return state.get();
    }

    @Override
    public Optional<FJLPlugin> getInstance() {
        synchronized (instances) {
            return instances.isEmpty() ? Optional.empty() : Optional.of(instances.getFirst());
        }
    }

    @Override
    public ClassLoader getClassLoader() {
        return classLoader;
    }

    @Override
    public PluginManifest getManifest() {
        return discovered.getManifest();
    }
}
