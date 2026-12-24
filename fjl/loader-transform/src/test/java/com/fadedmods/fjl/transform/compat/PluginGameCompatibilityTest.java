package com.fadedmods.fjl.transform.compat;

import org.junit.jupiter.api.BeforeEach;
import org.junit.jupiter.api.Test;

import java.io.IOException;
import java.net.URL;
import java.nio.file.FileSystemException;
import java.nio.file.Files;
import java.nio.file.Path;
import java.util.List;
import java.util.Locale;
import java.util.concurrent.TimeUnit;

import static org.junit.jupiter.api.Assertions.*;
import static org.junit.jupiter.api.Assumptions.assumeTrue;

class PluginGameCompatibilityTest {
    private Path root;

    @BeforeEach void sandbox() throws IOException {
        Path build = Path.of("build", "plugin-compatibility-tests").toAbsolutePath();
        Files.createDirectories(build);
        root = Files.createTempDirectory(build, "case-");
    }

    @Test void ownsOnlyTheSelectedArchive() throws Exception {
        Path plugin = jar(root.resolve("mods/Plugin/42/java/plugin.jar"));
        Path other = jar(root.resolve("mods/Other/42/java/other.jar"));
        var compatibility = new PluginGameCompatibility(LegacyGameCalls.NONE, List.of(plugin), null);

        assertTrue(compatibility.owns(plugin.toUri().toURL()));
        assertTrue(compatibility.owns(plugin.toUri().toURL()), "cached answer stays the same");
        assertFalse(compatibility.owns(other.toUri().toURL()));
        assertFalse(compatibility.owns(new URL("jrt:/java.base")));
        assertFalse(compatibility.owns(null));
    }

    /**
     * The owner's PC: the Zomboid folder is a junction to another drive. FJL discovers the plugin through the
     * link, and the system class loader reports the canonical path (link resolved) as the code source.
     */
    @Test void ownsAnArchiveDiscoveredThroughALinkedFolder() throws Exception {
        Path target = Files.createDirectories(root.resolve("real-home"));
        Path real = jar(target.resolve("mods/Plugin/42/java/plugin.jar"));
        Path home = link(root.resolve("linked-home"), target);
        Path discovered = home.resolve("mods/Plugin/42/java/plugin.jar");
        assertTrue(Files.isRegularFile(discovered));

        // What Instrumentation.appendToSystemClassLoaderSearch records for the discovered path.
        URL codeSource = discovered.toFile().getCanonicalFile().toURI().toURL();
        assumeTrue(!Path.of(codeSource.toURI()).equals(discovered.toAbsolutePath().normalize()),
                "this JDK did not resolve the link while canonicalizing");

        var discoveredThroughLink = new PluginGameCompatibility(LegacyGameCalls.NONE, List.of(discovered), null);
        assertTrue(discoveredThroughLink.owns(codeSource));
        assertTrue(discoveredThroughLink.owns(discovered.toUri().toURL()));

        var discoveredDirectly = new PluginGameCompatibility(LegacyGameCalls.NONE, List.of(real), null);
        assertTrue(discoveredDirectly.owns(discovered.toUri().toURL()), "a code source through the link is still the same archive");
        assertFalse(discoveredDirectly.owns(jar(target.resolve("mods/Other/other.jar")).toUri().toURL()));
    }

    private static Path jar(Path path) throws IOException {
        Files.createDirectories(path.getParent());
        return Files.write(path, new byte[]{'P', 'K', 5, 6});
    }

    /** A symbolic link, or on Windows without that privilege a directory junction. */
    private static Path link(Path link, Path target) throws Exception {
        try {
            return Files.createSymbolicLink(link, target);
        } catch (UnsupportedOperationException | FileSystemException unavailable) {
            assumeTrue(System.getProperty("os.name", "").toLowerCase(Locale.ROOT).contains("windows"),
                    "symbolic links unavailable: " + unavailable);
            Process mklink = new ProcessBuilder("cmd", "/c", "mklink", "/J", link.toString(), target.toString())
                    .redirectErrorStream(true).start();
            mklink.getInputStream().readAllBytes();
            assumeTrue(mklink.waitFor(30, TimeUnit.SECONDS) && mklink.exitValue() == 0 && Files.isDirectory(link),
                    "could not create a directory junction");
            return link;
        }
    }
}
