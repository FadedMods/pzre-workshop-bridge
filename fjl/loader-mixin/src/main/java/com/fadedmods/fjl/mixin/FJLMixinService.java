package com.fadedmods.fjl.mixin;

import org.objectweb.asm.ClassReader;
import org.objectweb.asm.tree.ClassNode;
import org.spongepowered.asm.launch.platform.container.ContainerHandleURI;
import org.spongepowered.asm.launch.platform.container.IContainerHandle;
import org.spongepowered.asm.logging.ILogger;
import org.spongepowered.asm.mixin.MixinEnvironment;
import org.spongepowered.asm.mixin.transformer.IMixinTransformerFactory;
import org.spongepowered.asm.service.IAdviceProvider;
import org.spongepowered.asm.service.IClassBytecodeProvider;
import org.spongepowered.asm.service.IClassProvider;
import org.spongepowered.asm.service.IClassTracker;
import org.spongepowered.asm.service.IFeatureValidator;
import org.spongepowered.asm.service.IMixinAuditTrail;
import org.spongepowered.asm.service.IMixinInternal;
import org.spongepowered.asm.service.IMixinService;
import org.spongepowered.asm.service.ITransformer;
import org.spongepowered.asm.service.ITransformerProvider;
import org.spongepowered.asm.util.ReEntranceLock;

import java.io.ByteArrayInputStream;
import java.io.IOException;
import java.io.InputStream;
import java.io.UncheckedIOException;
import java.net.JarURLConnection;
import java.net.URI;
import java.net.URL;
import java.util.Collection;
import java.util.Collections;
import java.util.Set;
import java.util.concurrent.ConcurrentHashMap;

/** Mixin host service backed by Java Instrumentation and the PZ application class loader. */
public final class FJLMixinService implements
        IMixinService,
        IClassProvider,
        IClassBytecodeProvider,
        ITransformerProvider,
        IClassTracker {

    private final ReEntranceLock lock = new ReEntranceLock(1);
    private final Set<String> invalidClasses = ConcurrentHashMap.newKeySet();

    @Override
    public String getName() {
        return "FJL/Instrumentation";
    }

    @Override
    public boolean isValid() {
        return true;
    }

    @Override
    public void prepare() {
    }

    @Override
    public MixinEnvironment.Phase getInitialPhase() {
        return MixinEnvironment.Phase.PREINIT;
    }

    @Override
    public void offer(IMixinInternal internal) {
        if (internal instanceof IMixinTransformerFactory factory) {
            FJLMixinRuntime.setTransformer(factory.createTransformer());
        }
    }

    @Override
    public void init() {
    }

    @Override
    public void beginPhase() {
    }

    @Override
    public void checkEnv(Object bootSource) {
    }

    @Override
    public ReEntranceLock getReEntranceLock() {
        return lock;
    }

    @Override
    public IClassProvider getClassProvider() {
        return this;
    }

    @Override
    public IClassBytecodeProvider getBytecodeProvider() {
        return this;
    }

    @Override
    public ITransformerProvider getTransformerProvider() {
        return this;
    }

    @Override
    public IClassTracker getClassTracker() {
        return this;
    }

    @Override
    public IMixinAuditTrail getAuditTrail() {
        return null;
    }

    @Override
    public IFeatureValidator getFeatureValidator() {
        return IFeatureValidator.ALLOW_ALL;
    }

    @Override
    public IAdviceProvider getAdviceProvider() {
        return IAdviceProvider.GENERIC;
    }

    @Override
    public Collection<String> getPlatformAgents() {
        return Collections.emptyList();
    }

    @Override
    public IContainerHandle getPrimaryContainer() {
        try {
            URI location = FJLMixinService.class.getProtectionDomain().getCodeSource().getLocation().toURI();
            return new ContainerHandleURI(location);
        } catch (Exception e) {
            throw new IllegalStateException("Cannot resolve the FJL agent container", e);
        }
    }

    @Override
    public Collection<IContainerHandle> getMixinContainers() {
        return Collections.emptyList();
    }

    @Override
    public InputStream getResourceAsStream(String name) {
        String normalized = name.startsWith("/") ? name.substring(1) : name;
        if (normalized.endsWith(".class")) {
            try {
                InputStream selected = InstalledClassOverrideLookup.openSelectedOverride(
                        normalized.substring(0, normalized.length() - ".class".length()));
                if (selected != null) {
                    return selected;
                }
            } catch (IOException failure) {
                throw new UncheckedIOException("Cannot read selected class resource " + normalized, failure);
            }
        }
        ClassLoader gameLoader = FJLMixinRuntime.getGameClassLoader();
        InputStream stream = gameLoader.getResourceAsStream(normalized);
        if (stream == null && gameLoader != ClassLoader.getSystemClassLoader()) {
            stream = ClassLoader.getSystemResourceAsStream(normalized);
        }
        if (stream == null) {
            stream = FJLMixinService.class.getClassLoader().getResourceAsStream(normalized);
        }
        return stream;
    }

    @Override
    public String getSideName() {
        return switch (FJLMixinRuntime.getEnvironment()) {
            case CLIENT -> "CLIENT";
            case SERVER -> "SERVER";
            case UNKNOWN -> "UNKNOWN";
        };
    }

    @Override
    public MixinEnvironment.CompatibilityLevel getMinCompatibilityLevel() {
        return MixinEnvironment.CompatibilityLevel.JAVA_17;
    }

    @Override
    public MixinEnvironment.CompatibilityLevel getMaxCompatibilityLevel() {
        return MixinEnvironment.CompatibilityLevel.JAVA_25;
    }

    @Override
    public ILogger getLogger(String name) {
        return FJLMixinLogger.get(name);
    }

    @Override
    public URL[] getClassPath() {
        return new URL[0];
    }

    @Override
    public Class<?> findClass(String name) throws ClassNotFoundException {
        return FJLMixinRuntime.getGameClassLoader().loadClass(name);
    }

    @Override
    public Class<?> findClass(String name, boolean initialize) throws ClassNotFoundException {
        return Class.forName(name, initialize, FJLMixinRuntime.getGameClassLoader());
    }

    @Override
    public Class<?> findAgentClass(String name, boolean initialize) throws ClassNotFoundException {
        return Class.forName(name, initialize, FJLMixinService.class.getClassLoader());
    }

    @Override
    public ClassNode getClassNode(String name) throws ClassNotFoundException, IOException {
        return getClassNode(name, true, 0);
    }

    @Override
    public ClassNode getClassNode(String name, boolean runTransformers)
            throws ClassNotFoundException, IOException {
        return getClassNode(name, runTransformers, 0);
    }

    @Override
    public ClassNode getClassNode(String name, boolean runTransformers, int readerFlags)
            throws ClassNotFoundException, IOException {
        String resource = name.replace('.', '/').replace('\\', '/') + ".class";
        // Mixin builds ClassInfo (members, hierarchy, frames) from these bytes. The immutable
        // startup selection takes precedence over loose files, as in preflight and definition.
        InputStream selected = InstalledClassOverrideLookup.openSelectedOverride(name);
        if (selected == null) selected = openAdaptedPluginClass(resource);
        try (InputStream stream = selected != null ? selected : getResourceAsStream(resource)) {
            if (stream == null) {
                throw new ClassNotFoundException(name);
            }
            ClassNode node = new ClassNode();
            new ClassReader(stream).accept(node, readerFlags);
            return node;
        }
    }

    /** Mixin reads method bodies directly before merging them into the game class. */
    private InputStream openAdaptedPluginClass(String resource) throws IOException {
        var compatibility = FJLMixinRuntime.getGameCompatibility();
        if (compatibility == null) return null;
        ClassLoader gameLoader = FJLMixinRuntime.getGameClassLoader();
        URL url = gameLoader.getResource(resource);
        if (url == null && gameLoader != ClassLoader.getSystemClassLoader()) {
            url = ClassLoader.getSystemResource(resource);
        }
        if (url == null || !"jar".equals(url.getProtocol()) || !(url.openConnection() instanceof JarURLConnection jar)
                || !compatibility.owns(jar.getJarFileURL())) return null;
        jar.setUseCaches(false);
        try (var stream = jar.getInputStream()) {
            return new ByteArrayInputStream(compatibility.rewrite(stream.readAllBytes()));
        }
    }

    @Override
    public Collection<ITransformer> getTransformers() {
        return Collections.emptyList();
    }

    @Override
    public Collection<ITransformer> getDelegatedTransformers() {
        return Collections.emptyList();
    }

    @Override
    public void addTransformerExclusion(String name) {
    }

    @Override
    public void registerInvalidClass(String className) {
        invalidClasses.add(className);
    }

    @Override
    public boolean isClassLoaded(String className) {
        if (invalidClasses.contains(className)) {
            return true;
        }
        for (Class<?> loaded : FJLMixinRuntime.getInstrumentation().getAllLoadedClasses()) {
            if (loaded.getName().equals(className)) {
                return true;
            }
        }
        return false;
    }

    @Override
    public String getClassRestrictions(String className) {
        return "";
    }
}
