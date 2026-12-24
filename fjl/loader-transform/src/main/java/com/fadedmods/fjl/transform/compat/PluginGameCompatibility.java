package com.fadedmods.fjl.transform.compat;

import com.fadedmods.fjl.api.FJLLogger;

import java.io.IOException;
import java.lang.instrument.ClassFileTransformer;
import java.net.URISyntaxException;
import java.net.URL;
import java.nio.file.Path;
import java.security.ProtectionDomain;
import java.util.Collection;
import java.util.Map;
import java.util.Set;
import java.util.concurrent.ConcurrentHashMap;
import java.util.stream.Collectors;
import java.util.stream.Stream;

/**
 * Applies legacy call adapters only to classes read from selected FJL plugin archives.
 *
 * <p>A selected archive matches both as discovered and by its real path. The JDK canonicalizes a JAR appended
 * to the system class loader, which resolves junctions and symbolic links. A plugin discovered through a linked
 * Zomboid folder (for example a {@code C:\Users\<name>\Zomboid} junction to another drive) therefore reports the
 * link target as its code source. Before 0.6.18 that never matched the discovered path, and the adapters
 * silently skipped every class loaded that way.
 */
public final class PluginGameCompatibility implements ClassFileTransformer {
    private final LegacyGameCalls calls;
    private final Set<Path> selected;
    private final FJLLogger logger;
    /** Code sources are few (one per archive or directory) while classes are many. */
    private final Map<String, Boolean> owned = new ConcurrentHashMap<>();

    public PluginGameCompatibility(LegacyGameCalls calls, Collection<Path> selected, FJLLogger logger) {
        this.calls = calls;
        this.selected = selected.stream().flatMap(PluginGameCompatibility::forms)
                .collect(Collectors.toUnmodifiableSet());
        this.logger = logger;
    }

    public boolean owns(URL jarUrl) {
        if (jarUrl == null || !"file".equals(jarUrl.getProtocol())) return false;
        return owned.computeIfAbsent(jarUrl.toExternalForm(), ignored -> {
            try {
                Path path = Path.of(jarUrl.toURI());
                return selected.contains(normalize(path)) || selected.contains(real(path));
            } catch (URISyntaxException | IllegalArgumentException failure) {
                return false;
            }
        });
    }

    public byte[] rewrite(byte[] bytes) {
        return calls.rewrite(bytes);
    }

    @Override
    public byte[] transform(ClassLoader loader, String name, Class<?> redefined,
                            ProtectionDomain domain, byte[] bytes) {
        if (name == null || bytes == null || domain == null || domain.getCodeSource() == null
                || !owns(domain.getCodeSource().getLocation())) return null;
        try {
            byte[] adapted = rewrite(bytes);
            if (adapted == bytes) return null;
            logger.debug("Adapted legacy game calls in " + name + " from " + domain.getCodeSource().getLocation());
            return adapted;
        } catch (RuntimeException failure) {
            logger.warn("Could not adapt legacy game calls in " + name + " from " + domain.getCodeSource().getLocation(), failure);
            return null;
        }
    }

    private static Stream<Path> forms(Path path) {
        return Stream.of(normalize(path), real(path)).distinct();
    }

    private static Path normalize(Path path) {
        return path.toAbsolutePath().normalize();
    }

    /** The path with links resolved, or the normalized path when it cannot be resolved. */
    private static Path real(Path path) {
        try {
            return path.toRealPath();
        } catch (IOException | SecurityException unavailable) {
            return normalize(path);
        }
    }
}
