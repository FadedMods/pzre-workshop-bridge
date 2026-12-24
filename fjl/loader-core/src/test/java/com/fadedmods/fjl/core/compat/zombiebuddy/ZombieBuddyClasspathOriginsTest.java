package com.fadedmods.fjl.core.compat.zombiebuddy;

import com.fadedmods.fjl.core.discovery.DiscoveredPlugin;
import org.junit.jupiter.api.Test;
import org.junit.jupiter.api.io.TempDir;
import java.io.IOException;
import java.net.URL;
import java.nio.file.Files;
import java.nio.file.Path;
import java.util.jar.JarEntry;
import java.util.jar.JarOutputStream;
import static org.junit.jupiter.api.Assertions.*;

class ZombieBuddyClasspathOriginsTest {
    @TempDir Path temporary;

    @Test void resourceRelativeModRejectsIdenticalEarlierCopiesButAcceptsItsOriginalJar() throws Exception {
        Path original = temporary.resolve("Workshop mod/media/java/Viewpoint.jar");
        Files.createDirectories(original.getParent());
        try (var output = new JarOutputStream(Files.newOutputStream(original))) {
            output.putNextEntry(new JarEntry("viewpoint/ModLua.class"));
            output.write(new byte[]{1, 2, 3}); output.closeEntry();
        }
        var plugin = new DiscoveredPlugin(original, null, "unused", "fixture", false,
                new ZombieBuddyMetadata("Viewpoint", "viewpoint", original.getParent().resolve("mod.info"), null, null, false));
        assertDoesNotThrow(() -> ZombieBuddyClasspathOrigins.check(plugin, resource(original)));
        Path copy = temporary.resolve("old-cache.jar"); Files.copy(original, copy);
        assertTrue(assertThrows(IOException.class, () -> ZombieBuddyClasspathOrigins.check(plugin, resource(copy)))
                .getMessage().contains("CodeSource"));
        Path loose = temporary.resolve("viewpoint/ModLua.class");
        Files.createDirectories(loose.getParent()); Files.write(loose, new byte[]{1, 2, 3});
        assertThrows(IOException.class, () -> ZombieBuddyClasspathOrigins.check(plugin, loose.toUri().toURL()));
        var ordinary = new DiscoveredPlugin(original, null, "unused", "fixture", false,
                new ZombieBuddyMetadata("Other", "other", original.getParent().resolve("mod.info"), null, null, false));
        assertDoesNotThrow(() -> ZombieBuddyClasspathOrigins.check(ordinary, resource(copy)));
    }

    private static URL resource(Path jar) throws Exception {
        return java.net.URI.create("jar:" + jar.toUri() + "!/viewpoint/ModLua.class").toURL();
    }
}
