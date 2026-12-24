package com.fadedmods.fjl.core.discovery;

import com.fadedmods.fjl.api.PluginEnvironment;
import java.nio.file.Path;
import java.util.Set;

/** A rejected executable candidate remains visible to session admission for its owning mod. */
public record DiscoveryRefusal(Path path, Set<String> ownerModIds, String pluginId,
                               boolean alwaysEnabled, PluginEnvironment environment, String reason,
                               boolean zombieBuddy) {
    public DiscoveryRefusal {
        ownerModIds = Set.copyOf(ownerModIds);
        pluginId = pluginId == null ? "" : pluginId;
    }

    public DiscoveryRefusal(Path path, Set<String> ownerModIds, String pluginId,
                            boolean alwaysEnabled, PluginEnvironment environment, String reason) {
        this(path, ownerModIds, pluginId, alwaysEnabled, environment, reason, false);
    }
}
