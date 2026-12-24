package com.fadedmods.fjl.core.compat.zombiebuddy;

import com.fadedmods.fjl.core.discovery.DiscoveredPlugin;
import com.fadedmods.fjl.core.log.FJLLoggerImpl;
import org.junit.jupiter.api.Test;
import org.junit.jupiter.api.io.TempDir;
import org.objectweb.asm.ClassReader;
import org.objectweb.asm.ClassWriter;
import org.objectweb.asm.Opcodes;

import java.lang.instrument.Instrumentation;
import java.lang.reflect.Proxy;
import java.net.URLClassLoader;
import java.nio.file.Files;
import java.nio.file.Path;
import java.util.List;
import java.util.concurrent.atomic.AtomicReference;
import java.util.jar.JarEntry;
import java.util.jar.JarOutputStream;

import static org.junit.jupiter.api.Assertions.*;

class ZombieBuddyClasspathAdmissionTest {
    @TempDir Path temporary;
    private final AtomicReference<Class<?>[]> loaded = new AtomicReference<>(new Class<?>[0]);

    @Test void identicalClassesOwnedByTwoSelectedModsStillRefuseBoth() throws Exception {
        DiscoveredPlugin first = plugin("first"), second = plugin("second");
        var refusals = runtime().preparationRefusals(List.of(first, second));
        assertEquals(2, refusals.size());
        for (String id : List.of(first.getId(), second.getId())) {
            assertTrue(refusals.get(id).contains("Java class collision between selected compatibility mods"), refusals.get(id));
            assertTrue(refusals.get(id).contains("classpathfixture.shared.Helper"));
        }
    }

    @Test void classLoadedBetweenPreflightAndPreparationIsRefused() throws Exception {
        DiscoveredPlugin plugin = plugin("first");
        ZombieBuddyRuntime runtime = runtime();
        assertTrue(runtime.preparationRefusals(List.of(plugin)).isEmpty());
        try (var earlierLoader = new URLClassLoader(new java.net.URL[]{plugin.getJarPath().toUri().toURL()}, null)) {
            loaded.set(new Class<?>[]{earlierLoader.loadClass("classpathfixture.first.Main")});
            var failure = assertThrows(java.io.IOException.class, () -> runtime.prepare(plugin));
            assertTrue(failure.getMessage().contains("Compatibility mod class already loaded"));
        }
    }

    @Test void definitionMustStillMatchAndOnlySystemDefinitionsAreConverted() throws Exception {
        DiscoveredPlugin plugin = plugin("first");
        ZombieBuddyRuntime runtime = runtime();
        runtime.prepare(plugin);
        String name = "classpathfixture/first/Main";
        byte[] original = mainClass(name, false);
        byte[] converted = runtime.transform(ClassLoader.getSystemClassLoader(), name, null, null, original);
        assertNotNull(converted);
        assertEquals(Opcodes.ACC_PUBLIC, new ClassReader(converted).getAccess() & Opcodes.ACC_PUBLIC);
        assertEquals(0, new ClassReader(original).getAccess() & Opcodes.ACC_PUBLIC, "Input must not be mutated");
        assertNull(runtime.transform(ClassLoader.getSystemClassLoader(), name, null, null, converted));
        assertNull(runtime.transform(new ClassLoader() {}, name, null, null, original));
        // This is valid bytecode of a different definition, such as a stale file or an earlier transformer.
        assertArrayEquals(new byte[]{0}, runtime.transform(ClassLoader.getSystemClassLoader(), name,
                null, null, mainClass(name, true)));
    }

    private ZombieBuddyRuntime runtime() {
        Instrumentation instrumentation = (Instrumentation) Proxy.newProxyInstance(getClass().getClassLoader(),
                new Class<?>[]{Instrumentation.class}, (proxy, method, args) -> {
                    if (method.getName().equals("getAllLoadedClasses")) return loaded.get();
                    // No JVM search-path registration in this fake; release the Windows file handle.
                    if (method.getName().equals("appendToSystemClassLoaderSearch")) {
                        ((java.util.jar.JarFile) args[0]).close();
                        return null;
                    }
                    if (method.getReturnType() == boolean.class) return true;
                    return null;
                });
        return new ZombieBuddyRuntime(instrumentation, FJLLoggerImpl.bootstrap(false), temporary.resolve("loader"));
    }

    private DiscoveredPlugin plugin(String id) throws Exception {
        Path root = temporary.resolve(id), version = root.resolve("42");
        Files.createDirectories(version);
        Files.writeString(version.resolve("mod.info"), "id=" + id + "\njavaPkgName=classpathfixture." + id
                + "\njavaJarFile=fixture.jar\n");
        try (JarOutputStream output = new JarOutputStream(Files.newOutputStream(version.resolve("fixture.jar")))) {
            for (String name : List.of("classpathfixture/" + id + "/Main", "classpathfixture/shared/Helper")) {
                output.putNextEntry(new JarEntry(name + ".class"));
                output.write(mainClass(name, false));
                output.closeEntry();
            }
        }
        return ZombieBuddyDiscovery.discover(root, "fixture", "42.20.4");
    }

    private static byte[] mainClass(String name, boolean different) {
        ClassWriter writer = new ClassWriter(0);
        writer.visit(Opcodes.V17, Opcodes.ACC_FINAL, name, null, "java/lang/Object", null);
        if (different) writer.visitField(Opcodes.ACC_PUBLIC, "differentVersion", "I", null, null).visitEnd();
        var main = writer.visitMethod(Opcodes.ACC_STATIC, "main", "([Ljava/lang/String;)V", null, null);
        main.visitCode(); main.visitInsn(Opcodes.RETURN); main.visitMaxs(0, 1); main.visitEnd();
        writer.visitEnd();
        return writer.toByteArray();
    }
}
