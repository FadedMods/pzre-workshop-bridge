package com.fadedmods.fjl.core.compat.zombiebuddy;

import com.fadedmods.fjl.core.discovery.DiscoveredPlugin;
import java.io.IOException;
import java.net.JarURLConnection;
import java.net.URL;
import java.nio.file.Files;
import java.nio.file.Path;

/** Protect resource-relative mods from adopting a byte-identical JAR at the wrong location. */
final class ZombieBuddyClasspathOrigins {
    private ZombieBuddyClasspathOrigins() {}

    static void check(DiscoveredPlugin plugin, URL resource) throws IOException {
        if (!"Viewpoint".equals(plugin.getZombieBuddyMetadata().modId())
                || !"viewpoint".equals(plugin.getZombieBuddyMetadata().packageName())) return;
        try {
            var connection = resource.openConnection();
            connection.setUseCaches(false);
            if (connection instanceof JarURLConnection jar && "file".equals(jar.getJarFileURL().getProtocol())
                    && Files.isSameFile(Path.of(jar.getJarFileURL().toURI()), plugin.getJarPath())) return;
        } catch (java.net.URISyntaxException | RuntimeException failure) {
            throw new IOException("Cannot verify Viewpoint resource origin: " + resource, failure);
        }
        throw new IOException("Viewpoint requires its original mod JAR location for Lua resources; an earlier classpath copy at "
                + resource + " would change its CodeSource. Remove that earlier copy and fully restart PZ");
    }
}
