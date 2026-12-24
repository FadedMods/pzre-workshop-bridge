package com.fadedmods.fjl.core.discovery;

import com.fadedmods.fjl.api.PluginManifest;
import com.fadedmods.fjl.core.compat.zombiebuddy.ZombieBuddyMetadata;

import java.nio.file.Path;
import java.util.LinkedHashSet;
import java.util.Set;

public final class DiscoveredPlugin {

    private final Path jarPath;
    private final Set<Path> equivalentJarPaths = new LinkedHashSet<>();
    private final PluginManifest manifest;
    private final String sha256;
    private final String source;
    private final boolean alwaysEnabled;
    private final ZombieBuddyMetadata zombieBuddyMetadata;

    public DiscoveredPlugin(Path jarPath, PluginManifest manifest, String sha256, String source, boolean alwaysEnabled) {
        this(jarPath, manifest, sha256, source, alwaysEnabled, null);
    }

    public DiscoveredPlugin(Path jarPath, PluginManifest manifest, String sha256, String source,
                            boolean alwaysEnabled, ZombieBuddyMetadata zombieBuddyMetadata) {
        this.jarPath = jarPath;
        this.equivalentJarPaths.add(jarPath);
        this.manifest = manifest;
        this.sha256 = sha256;
        this.source = source;
        this.alwaysEnabled = alwaysEnabled;
        this.zombieBuddyMetadata = zombieBuddyMetadata;
    }

    public boolean isZombieBuddy() { return zombieBuddyMetadata != null; }

    public ZombieBuddyMetadata getZombieBuddyMetadata() { return zombieBuddyMetadata; }

    public Path getJarPath() {
        return jarPath;
    }

    public Set<Path> getEquivalentJarPaths() {
        return Set.copyOf(equivalentJarPaths);
    }

    void addEquivalentJarPath(Path path) {
        equivalentJarPaths.add(path);
    }

    public PluginManifest getManifest() {
        return manifest;
    }

    public String getSha256() {
        return sha256;
    }

    public String getSource() {
        return source;
    }

    public boolean isAlwaysEnabled() {
        return alwaysEnabled;
    }

    public String getId() {
        return manifest.getId();
    }
}
