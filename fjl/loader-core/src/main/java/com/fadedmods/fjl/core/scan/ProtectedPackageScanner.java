package com.fadedmods.fjl.core.scan;

import java.io.IOException;
import java.nio.file.Path;
import java.util.ArrayList;
import java.util.Enumeration;
import java.util.List;
import java.util.jar.JarEntry;
import java.util.jar.JarFile;

/**
 * Rejects plugins that bundle Project Zomboid or other protected namespaces.
 */
public final class ProtectedPackageScanner {

    private static final String[] PROTECTED_PREFIXES = {
            "zombie/",
            "se/krka/",
            "org/lwjgl/",
            "org/lwjglx/",
            "org/spongepowered/",
            "com/fadedmods/fjl/"
    };

    private static final String[] PROTECTED_DOT = {
            "zombie.",
            "se.krka.",
            "org.lwjgl.",
            "org.lwjglx.",
            "org.spongepowered.",
            "com.fadedmods.fjl."
    };

    /** Bundled LWJGL entries are libraries the game loader already provides;
     *  ZombieBuddy mods may ship them without shadowing game or loader code. */
    public List<String> findProtectedPackages(Path jarPath, boolean allowBundledLibraries) throws IOException {
        List<String> hits = findProtectedPackages(jarPath);
        if (allowBundledLibraries)
            hits.removeIf(name -> name.contains("org/lwjgl/") || name.contains("org/lwjglx/"));
        return hits;
    }

    public List<String> findProtectedPackages(Path jarPath) throws IOException {
        List<String> hits = new ArrayList<>();
        try (JarFile jar = new JarFile(jarPath.toFile())) {
            Enumeration<JarEntry> entries = jar.entries();
            while (entries.hasMoreElements()) {
                JarEntry entry = entries.nextElement();
                String name = entry.getName();
                if (!name.endsWith(".class") || name.contains("module-info")) {
                    continue;
                }
                for (String prefix : PROTECTED_PREFIXES) {
                    if (name.startsWith(prefix) || name.contains("/" + prefix)) {
                        hits.add(name);
                        break;
                    }
                }
            }
        }
        return hits;
    }

    public static boolean isProtectedClassName(String binaryName) {
        if (binaryName == null) {
            return false;
        }
        String n = binaryName.replace('/', '.');
        for (String p : PROTECTED_DOT) {
            if (n.startsWith(p)) {
                return true;
            }
        }
        return false;
    }
}
