package com.fadedmods.fjl.core.classloading;

import com.fadedmods.fjl.api.FJLPlugin;
import com.fadedmods.fjl.core.LoaderEngine;
import org.junit.jupiter.api.Test;
import org.junit.jupiter.api.io.TempDir;

import java.nio.file.Files;
import java.nio.file.Path;
import java.util.jar.JarOutputStream;

import static org.junit.jupiter.api.Assertions.assertSame;
import static org.junit.jupiter.api.Assertions.assertThrows;

class PluginClassLoaderTest {

    @Test
    void exposesApiButHidesLoaderImplementation(@TempDir Path temp) throws Exception {
        Path jar = temp.resolve("plugin.jar");
        try (JarOutputStream ignored = new JarOutputStream(Files.newOutputStream(jar))) {
            // Empty plugin archive is enough to exercise parent visibility.
        }
        try (PluginClassLoader loader = new PluginClassLoader("faded.test", jar, getClass().getClassLoader())) {
            assertSame(FJLPlugin.class, loader.loadClass(FJLPlugin.class.getName()));
            assertThrows(ClassNotFoundException.class, () -> loader.loadClass(LoaderEngine.class.getName()));
        }
    }
}
