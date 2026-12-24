package com.fadedmods.fjl.core.scan;

import org.junit.jupiter.api.Test;
import org.junit.jupiter.api.io.TempDir;

import java.io.OutputStream;
import java.nio.file.Files;
import java.nio.file.Path;
import java.util.List;
import java.util.jar.JarEntry;
import java.util.jar.JarOutputStream;

import static org.junit.jupiter.api.Assertions.assertFalse;
import static org.junit.jupiter.api.Assertions.assertTrue;

class ProtectedPackageScannerTest {

    @Test
    void detectsZombieClasses(@TempDir Path dir) throws Exception {
        Path jar = dir.resolve("bad.jar");
        try (JarOutputStream jos = new JarOutputStream(Files.newOutputStream(jar))) {
            jos.putNextEntry(new JarEntry("zombie/iso/IsoObject.class"));
            jos.write(new byte[]{(byte) 0xCA, (byte) 0xFE, (byte) 0xBA, (byte) 0xBE});
            jos.closeEntry();
        }
        List<String> hits = new ProtectedPackageScanner().findProtectedPackages(jar);
        assertFalse(hits.isEmpty());
    }

    @Test
    void allowsNormalPlugin(@TempDir Path dir) throws Exception {
        Path jar = dir.resolve("good.jar");
        try (JarOutputStream jos = new JarOutputStream(Files.newOutputStream(jar))) {
            jos.putNextEntry(new JarEntry("com/fadedmods/example/ExamplePlugin.class"));
            jos.write(new byte[]{(byte) 0xCA, (byte) 0xFE, (byte) 0xBA, (byte) 0xBE});
            jos.closeEntry();
        }
        List<String> hits = new ProtectedPackageScanner().findProtectedPackages(jar);
        assertTrue(hits.isEmpty());
    }

    @Test
    void detectsKrkaAndBundledMixinClasses(@TempDir Path dir) throws Exception {
        Path jar = dir.resolve("bad-libraries.jar");
        try (JarOutputStream jos = new JarOutputStream(Files.newOutputStream(jar))) {
            jos.putNextEntry(new JarEntry("se/krka/kahlua/vm/KahluaTable.class"));
            jos.write(new byte[]{1});
            jos.closeEntry();
            jos.putNextEntry(new JarEntry("org/spongepowered/asm/mixin/Mixins.class"));
            jos.write(new byte[]{1});
            jos.closeEntry();
        }
        List<String> hits = new ProtectedPackageScanner().findProtectedPackages(jar);
        assertTrue(hits.stream().anyMatch(s -> s.startsWith("se/krka/")));
        assertTrue(hits.stream().anyMatch(s -> s.startsWith("org/spongepowered/")));
    }
}
