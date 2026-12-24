package com.fadedmods.fjl.core.compat.zombiebuddy;

import com.fadedmods.fjl.core.discovery.DiscoveredPlugin;
import com.fadedmods.fjl.core.enabled.ModIdAliases;
import com.fadedmods.fjl.core.util.HashUtil;
import com.fadedmods.fjl.transform.compat.LegacyGameCalls;

import java.io.IOException;
import java.util.ArrayList;
import java.util.Collection;
import java.util.HashMap;
import java.util.LinkedHashMap;
import java.util.LinkedHashSet;
import java.util.List;
import java.util.Map;
import java.util.Set;

/**
 * Bytecode-only previews for the Mods screen, independent of selected runtime admission.
 * A preview never publishes a JAR, registers a patch, or initializes a mod class.
 */
final class ZombieBuddyMenuEligibility {
    private final List<DiscoveredPlugin> known;
    private final ClassLoader resources;
    private final LegacyGameCalls legacyGameCalls;
    private final ModIdAliases modIdAliases;
    private final Map<String, List<DiscoveredPlugin>> owners = new LinkedHashMap<>();
    private final Map<String, Boolean> admissionCache = new HashMap<>();

    ZombieBuddyMenuEligibility(List<DiscoveredPlugin> candidates, ClassLoader resources) {
        this(candidates, resources, LegacyGameCalls.NONE, ModIdAliases.EMPTY);
    }

    ZombieBuddyMenuEligibility(List<DiscoveredPlugin> candidates, ClassLoader resources, LegacyGameCalls legacyGameCalls,
                              ModIdAliases modIdAliases) {
        known = candidates.stream().filter(DiscoveredPlugin::isZombieBuddy).toList();
        this.resources = resources;
        this.legacyGameCalls = legacyGameCalls;
        this.modIdAliases = modIdAliases;
        for (DiscoveredPlugin plugin : known)
            owners.computeIfAbsent(owner(plugin), ignored -> new ArrayList<>()).add(plugin);
    }

    /**
     * Runtime refusals stay authoritative, including when a failed plugin is a preview dependency.
     * Hashes are rechecked because Workshop can replace a JAR after the preview was constructed.
     */
    synchronized Set<String> eligibleModIds(Set<String> refusedPluginIds) {
        Set<String> refusedOwners = new LinkedHashSet<>();
        Set<String> permittedIds = new LinkedHashSet<>();
        for (DiscoveredPlugin plugin : known)
            if (refusedPluginIds.contains(plugin.getId())) refusedOwners.add(owner(plugin));
            else permittedIds.add(plugin.getId());
        Map<String, Boolean> unchanged = new HashMap<>();
        Set<String> eligible = new LinkedHashSet<>();
        for (DiscoveredPlugin candidate : known) {
            if (refusedOwners.contains(owner(candidate))) continue;
            if (owners.get(owner(candidate)).stream()
                    .filter(plugin -> permittedIds.contains(plugin.getId())).count() != 1) continue;
            Map<String, DiscoveredPlugin> required = new LinkedHashMap<>();
            if (!collectRequired(candidate, permittedIds, required)) continue;
            List<DiscoveredPlugin> closure = List.copyOf(required.values());
            if (closure.stream().anyMatch(plugin ->
                    refusedPluginIds.contains(plugin.getId()) || refusedOwners.contains(owner(plugin))
                            || !unchanged.computeIfAbsent(plugin.getId(), ignored -> unchanged(plugin)))) continue;
            String key = closure.stream().map(DiscoveredPlugin::getId).sorted()
                    .collect(java.util.stream.Collectors.joining(";"));
            // Only this candidate and its explicit Java requirements form the preview set.
            // Unselected alternatives must not collide with or contribute patches to it.
            if (admissionCache.computeIfAbsent(key, ignored ->
                    ZombieBuddyAdmission.inspect(closure, known, resources, legacyGameCalls, modIdAliases).refusals.isEmpty()))
                eligible.add(owner(candidate));
        }
        return Set.copyOf(eligible);
    }

    private boolean collectRequired(DiscoveredPlugin plugin, Set<String> permittedIds,
                                    Map<String, DiscoveredPlugin> required) {
        if (!permittedIds.contains(plugin.getId())) return false;
        if (required.putIfAbsent(plugin.getId(), plugin) != null) return true;
        for (String dependency : plugin.getZombieBuddyMetadata().requiredModIds()) {
            String modId = ZombieBuddyRuntime.normalizeModId(modIdAliases.resolve(dependency));
            if (modId.equalsIgnoreCase("ZombieBuddy") || modId.equals(owner(plugin))) continue;
            Collection<DiscoveredPlugin> matches = owners.get(modId);
            if (matches == null) continue; // Real Lua dependencies remain PZ's responsibility.
            List<DiscoveredPlugin> allowed = matches.stream()
                    .filter(candidate -> permittedIds.contains(candidate.getId())).toList();
            // An ambiguous Java provider cannot be guessed from the subscriptions alone.
            if (allowed.size() != 1 || !collectRequired(allowed.getFirst(), permittedIds, required)) return false;
        }
        return true;
    }

    private static String owner(DiscoveredPlugin plugin) {
        return ZombieBuddyRuntime.normalizeModId(plugin.getZombieBuddyMetadata().modId());
    }

    private static boolean unchanged(DiscoveredPlugin plugin) {
        try { return HashUtil.sha256(plugin.getJarPath()).equals(plugin.getSha256()); }
        catch (IOException | RuntimeException failure) { return false; }
    }
}
