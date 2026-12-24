package com.fadedmods.fjl.core.enabled;

import com.fadedmods.fjl.api.FJLLogger;
import com.fadedmods.fjl.core.compat.zombiebuddy.ZombieBuddyDiscovery;

import java.io.IOException;
import java.nio.charset.StandardCharsets;
import java.nio.file.Files;
import java.nio.file.Path;
import java.util.Collection;
import java.util.HashMap;
import java.util.HashSet;
import java.util.Map;
import java.util.Set;

/** The game mod IDs visible before PZ loads its active mod list. */
public final class ModIdAliases {
    public static final ModIdAliases EMPTY = new ModIdAliases(Map.of(), Map.of());

    private final Map<Path, String> owners;
    private final Map<String, String> aliases;

    private ModIdAliases(Map<Path, String> owners, Map<String, String> aliases) {
        this.owners = Map.copyOf(owners);
        this.aliases = Map.copyOf(aliases);
    }

    public static ModIdAliases read(Collection<Path> modRoots, String gameVersion, FJLLogger logger) {
        Map<Path, String> owners = new HashMap<>();
        Map<String, String> currentIds = new HashMap<>();
        Map<String, Set<String>> previousIds = new HashMap<>();
        for (Path root : modRoots) {
            try {
                Path info = ZombieBuddyDiscovery.selectVersionDirectory(root, gameVersion).resolve("mod.info");
                if (!Files.isRegularFile(info)) info = root.resolve("common/mod.info");
                if (!Files.isRegularFile(info)) continue;

                String id = "";
                Set<String> previous = new HashSet<>();
                for (String line : Files.readAllLines(info, StandardCharsets.UTF_8)) {
                    if (line.startsWith("id=")) {
                        String declared = line.substring("id=".length()).trim();
                        if (!declared.isEmpty()) id = declared;
                    } else if (line.startsWith("renamedFromId=")) {
                        String oldId = EnabledModResolver.normalizeModId(line.substring("renamedFromId=".length()));
                        if (!oldId.isEmpty()) previous.add(oldId);
                    }
                }
                String key = EnabledModResolver.normalizeModId(id);
                if (key.isEmpty()) continue;
                owners.put(root.toAbsolutePath().normalize(), id);
                currentIds.putIfAbsent(key, id);
                // Copies of a mod can have different metadata. Only use renames agreed by every copy.
                previousIds.merge(key, previous, (first, next) -> {
                    first.retainAll(next);
                    return first;
                });
            } catch (IOException | IllegalArgumentException failure) {
                logger.warn("Could not read game mod IDs under " + root, failure);
            }
        }

        Map<String, String> aliases = new HashMap<>();
        Set<String> ambiguous = new HashSet<>();
        previousIds.forEach((current, previous) -> {
            for (String oldId : previous) {
                if (currentIds.containsKey(oldId)) continue;
                String existing = aliases.putIfAbsent(oldId, currentIds.get(current));
                if (existing != null) ambiguous.add(oldId);
            }
        });
        for (String oldId : ambiguous) {
            aliases.remove(oldId);
            logger.warn("Ignoring ambiguous renamedFromId '" + oldId + "' claimed by multiple installed mods");
        }
        return new ModIdAliases(owners, aliases);
    }

    public String resolve(String id) {
        return aliases.getOrDefault(EnabledModResolver.normalizeModId(id), id);
    }

    String ownerOf(Path jar) {
        for (Path parent = jar.toAbsolutePath().normalize().getParent(); parent != null; parent = parent.getParent()) {
            String owner = owners.get(parent);
            if (owner != null) return owner;
        }
        return null;
    }
}
