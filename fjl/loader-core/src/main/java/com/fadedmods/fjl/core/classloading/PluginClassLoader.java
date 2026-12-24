package com.fadedmods.fjl.core.classloading;

import java.io.IOException;
import java.net.URL;
import java.net.URLClassLoader;
import java.nio.file.Path;
import java.util.ArrayList;
import java.util.List;

/**
 * Deterministic per-plugin classloader.
 * Parent-first for protected / shared namespaces; child-first otherwise.
 * Can see declared plugin dependency classloaders.
 */
public final class PluginClassLoader extends URLClassLoader {

    private static final String[] PARENT_FIRST = {
            "java.",
            "javax.",
            "jdk.",
            "sun.",
            "com.sun.",
            "zombie.",
            "se.krka.",
            "org.lwjgl.",
            "org.lwjglx.",
            "org.spongepowered.",
            "com.fadedmods.fjl.api.",
            "com.google.gson."
    };

    private static final String[] LOADER_INTERNAL = {
            "com.fadedmods.fjl.core.",
            "com.fadedmods.fjl.agent.",
            "com.fadedmods.fjl.transform.",
            "com.fadedmods.fjl.mixin.",
            "com.fadedmods.fjl.sdk."
    };

    private final String pluginId;
    private final boolean parentFirstPluginCode;
    private final List<PluginClassLoader> dependencies = new ArrayList<>();

    static {
        ClassLoader.registerAsParallelCapable();
    }

    public PluginClassLoader(String pluginId, Path jar, ClassLoader parent) throws IOException {
        this(pluginId, jar, parent, false);
    }

    public PluginClassLoader(
            String pluginId,
            Path jar,
            ClassLoader parent,
            boolean parentFirstPluginCode
    ) throws IOException {
        super(pluginId, new URL[]{jar.toUri().toURL()}, parent);
        this.pluginId = pluginId;
        this.parentFirstPluginCode = parentFirstPluginCode;
    }

    public void addDependency(PluginClassLoader dependency) {
        if (dependency != null && dependency != this) {
            dependencies.add(dependency);
        }
    }

    public String getPluginId() {
        return pluginId;
    }

    @Override
    protected Class<?> loadClass(String name, boolean resolve) throws ClassNotFoundException {
        synchronized (getClassLoadingLock(name)) {
            if (isLoaderInternal(name)) {
                throw new ClassNotFoundException(name + " is an FJL implementation class, not public plugin API");
            }
            Class<?> c = findLoadedClass(name);
            if (c != null) {
                return finish(c, resolve);
            }

            if (parentFirstPluginCode || isParentFirst(name)) {
                try {
                    c = getParent().loadClass(name);
                    return finish(c, resolve);
                } catch (ClassNotFoundException ignored) {
                    // fall through
                }
            }

            try {
                c = findClass(name);
                return finish(c, resolve);
            } catch (ClassNotFoundException ignored) {
                // try dependencies
            }

            for (PluginClassLoader dep : dependencies) {
                try {
                    c = dep.loadClass(name);
                    return finish(c, resolve);
                } catch (ClassNotFoundException ignored) {
                    // continue
                }
            }

            if (!parentFirstPluginCode && !isParentFirst(name)) {
                try {
                    c = getParent().loadClass(name);
                    return finish(c, resolve);
                } catch (ClassNotFoundException ignored) {
                    // fall through
                }
            }

            throw new ClassNotFoundException(name + " (plugin=" + pluginId + ")");
        }
    }

    private Class<?> finish(Class<?> c, boolean resolve) {
        if (resolve) {
            resolveClass(c);
        }
        return c;
    }

    private static boolean isParentFirst(String name) {
        for (String prefix : PARENT_FIRST) {
            if (name.startsWith(prefix)) {
                return true;
            }
        }
        return false;
    }

    private static boolean isLoaderInternal(String name) {
        for (String prefix : LOADER_INTERNAL) {
            if (name.startsWith(prefix)) {
                return true;
            }
        }
        return false;
    }
}
