package com.fadedmods.fjl.core.compat.zombiebuddy;

import com.fadedmods.fjl.core.discovery.DiscoveredPlugin;
import com.fadedmods.fjl.core.enabled.ModIdAliases;
import com.fadedmods.fjl.core.util.HashUtil;
import com.fadedmods.fjl.transform.compat.LegacyGameCalls;
import net.bytebuddy.dynamic.ClassFileLocator;

import java.io.IOException;
import java.util.*;

/** A bytecode-only admission pass over the selected set. Never initializes game or mod classes. */
final class ZombieBuddyAdmission {
    final Map<String, ZombieBuddyJar> jars = new LinkedHashMap<>();
    final Map<String, List<ZombieBuddyJar.PatchSpec>> effectivePatches = new LinkedHashMap<>();
    final Map<String, Set<String>> dependencies = new LinkedHashMap<>();
    final Map<String, String> refusals = new LinkedHashMap<>();
    final Map<String, List<String>> notes = new LinkedHashMap<>();
    final List<DiscoveredPlugin> order = new ArrayList<>();
    private final ModIdAliases modIdAliases;

    private ZombieBuddyAdmission(ModIdAliases modIdAliases) {
        this.modIdAliases = modIdAliases;
    }

    static ZombieBuddyAdmission inspect(List<DiscoveredPlugin> selected, List<DiscoveredPlugin> known,
                                        ClassLoader resources) {
        return inspect(selected, known, resources, LegacyGameCalls.NONE);
    }

    static ZombieBuddyAdmission inspect(List<DiscoveredPlugin> selected, List<DiscoveredPlugin> known,
                                        ClassLoader resources, LegacyGameCalls legacyGameCalls) {
        return inspect(selected, known, resources, legacyGameCalls, ModIdAliases.EMPTY);
    }

    static ZombieBuddyAdmission inspect(List<DiscoveredPlugin> selected, List<DiscoveredPlugin> known,
                                        ClassLoader resources, LegacyGameCalls legacyGameCalls, ModIdAliases modIdAliases) {
        ZombieBuddyAdmission plan = new ZombieBuddyAdmission(modIdAliases);
        Map<String, DiscoveredPlugin> byId = new LinkedHashMap<>();
        Map<String, String> modOwners = new LinkedHashMap<>();
        Set<String> knownModIds = new HashSet<>();
        for (DiscoveredPlugin plugin : known) if (plugin.isZombieBuddy())
            knownModIds.add(ZombieBuddyRuntime.normalizeModId(plugin.getZombieBuddyMetadata().modId()));
        // These published bridges use reflection, so their required Java owner is not in a descriptor.
        knownModIds.add("Viewpoint");
        knownModIds.add("pz3d");
        for (DiscoveredPlugin plugin : selected) {
            if (!plugin.isZombieBuddy()) continue;
            byId.put(plugin.getId(), plugin);
            String owner = ZombieBuddyRuntime.normalizeModId(plugin.getZombieBuddyMetadata().modId());
            String prior = modOwners.putIfAbsent(owner, plugin.getId());
            if (prior != null && !prior.equals(plugin.getId())) {
                plan.refusals.put(prior, "Multiple selected Java definitions for mod " + owner);
                plan.refusals.put(plugin.getId(), "Multiple selected Java definitions for mod " + owner);
            }
            plan.dependencies.put(plugin.getId(), new LinkedHashSet<>());
            plan.notes.put(plugin.getId(), new ArrayList<>());
            try {
                if (!HashUtil.sha256(plugin.getJarPath()).equals(plugin.getSha256()))
                    throw new IOException("Java JAR changed after discovery");
                ZombieBuddyJar jar = ZombieBuddyJar.read(plugin, resources, legacyGameCalls);
                if (jar.preload && !Boolean.parseBoolean(System.getProperty("fjl.zombieBuddyPreload", "true")))
                    throw new IOException("javaPreload disabled by fjl.zombieBuddyPreload=false");
                plan.jars.put(plugin.getId(), jar);
            } catch (Exception | LinkageError failure) {
                plan.refusals.put(plugin.getId(), message(failure));
            }
        }
        Map<String, String> classOwners = new LinkedHashMap<>();
        plan.jars.forEach((id, jar) -> jar.classes.keySet().forEach(name -> {
            String prior = classOwners.putIfAbsent(name, id);
            if (prior != null && !prior.equals(id)) {
                String reason = "Java class collision between selected compatibility mods " + prior + " and " + id + ": " + name
                        + "; select only one provider";
                plan.refusals.putIfAbsent(prior, reason);
                plan.refusals.putIfAbsent(id, reason);
            }
        }));
        for (DiscoveredPlugin plugin : byId.values()) {
            String id = plugin.getId();
            Set<String> deps = plan.dependencies.get(id);
            for (String required : plugin.getZombieBuddyMetadata().requiredModIds()) {
                String modId = ZombieBuddyRuntime.normalizeModId(modIdAliases.resolve(required));
                if (modId.equalsIgnoreCase("ZombieBuddy")) continue;
                String owner = modOwners.get(modId);
                if (owner != null && !owner.equals(id)) deps.add(owner);
                else if (owner == null && knownModIds.contains(modId))
                    plan.refusals.putIfAbsent(id, "Required Java mod is not selected or could not be discovered: " + modId);
            }
            ZombieBuddyJar jar = plan.jars.get(id);
            if (jar == null) continue;
            List<ZombieBuddyJar.PatchSpec> effective = new ArrayList<>();
            for (var patch : jar.patches) {
                String owner = classOwners.get(patch.targetClass());
                if (owner != null) {
                    if (!owner.equals(id)) deps.add(owner);
                    effective.add(patch);
                } else if (gameTarget(patch.targetClass())) {
                    effective.add(patch);
                } else if (ZombieBuddyProfiles.isOptionalPatch(plugin, patch)) {
                    plan.notes.get(id).add("Dormant optional integration: " + patch.targetClass() + "#" + patch.methodName());
                } else {
                    plan.refusals.putIfAbsent(id, "Patch target is not owned by a selected Java mod or game library: " + patch.targetClass());
                }
            }
            plan.effectivePatches.put(id, List.copyOf(effective));
        }
        plan.propagateRefusals();
        Set<String> visiting = new LinkedHashSet<>(), visited = new HashSet<>();
        for (String id : byId.keySet().stream().sorted().toList()) plan.visit(id, byId, visiting, visited);
        plan.propagateRefusals();
        // Compile the actual combined patch stack. Rebuild after a refusal so no remaining mod
        // can accidentally validate against a class supplied exclusively by a refused dependency.
        boolean changed;
        boolean[] dropped = {false};
        do {
            dropped[0] = false;
            int prior = plan.refusals.size();
            Map<String, byte[]> classes = new LinkedHashMap<>();
            Map<String, List<ZombieBuddyJar.PatchSpec>> targets = new LinkedHashMap<>();
            Map<String, Set<String>> targetOwners = new LinkedHashMap<>();
            for (DiscoveredPlugin plugin : plan.order) {
                String id = plugin.getId();
                if (plan.refusals.containsKey(id)) continue;
                ZombieBuddyJar jar = plan.jars.get(id);
                classes.putAll(jar.classes);
                for (var patch : plan.effectivePatches.getOrDefault(id, List.of())) {
                    targets.computeIfAbsent(patch.targetClass(), ignored -> new ArrayList<>()).add(patch);
                    targetOwners.computeIfAbsent(patch.targetClass(), ignored -> new LinkedHashSet<>()).add(id);
                }
            }
            try (var locator = new ClassFileLocator.Compound(new ClassFileLocator.Simple(classes),
                    ClassFileLocator.ForClassLoader.of(resources))) {
                for (var target : targets.entrySet()) {
                    try {
                        var bytes = locator.locate(target.getKey());
                        if (!bytes.isResolved()) throw new IOException("Patch target not found: " + target.getKey());
                        ZombieBuddyRuntime.compilePatches(target.getKey(), bytes.resolve(), target.getValue(), locator, null);
                    } catch (Exception | LinkageError failure) {
                        // A target the fork does not carry leaves its patches
                        // dormant; the mod and its remaining patches continue.
                        for (var patch : target.getValue())
                            for (String id : targetOwners.get(target.getKey()))
                                plan.notes.get(id).add("Dormant patch: " + patch.targetClass() + "#"
                                        + patch.methodName() + ": " + message(failure));
                        for (String id : targetOwners.get(target.getKey())) {
                            var remaining = new ArrayList<>(plan.effectivePatches.get(id));
                            remaining.removeIf(patch -> patch.targetClass().equals(target.getKey()));
                            plan.effectivePatches.put(id, List.copyOf(remaining));
                        }
                        dropped[0] = true;
                    }
                }
            } catch (IOException failure) {
                byId.keySet().forEach(id -> plan.refusals.putIfAbsent(id, message(failure)));
            }
            plan.propagateRefusals();
            changed = prior != plan.refusals.size() || dropped[0];
        } while (changed);
        plan.propagateRefusals();
        plan.order.removeIf(p -> plan.refusals.containsKey(p.getId()));
        return plan;
    }

    private void visit(String id, Map<String, DiscoveredPlugin> plugins, Set<String> visiting, Set<String> visited) {
        if (refusals.containsKey(id) || visited.contains(id)) return;
        if (!visiting.add(id)) {
            visiting.forEach(member -> refusals.putIfAbsent(member, "Java dependency cycle: " + visiting));
            return;
        }
        for (String dependency : dependencies.getOrDefault(id, Set.of()).stream().sorted().toList()) visit(dependency, plugins, visiting, visited);
        // loadModAfter affects order when present, but never makes an absent mod required.
        for (String after : plugins.get(id).getZombieBuddyMetadata().loadAfterModIds()) {
            String modId = ZombieBuddyRuntime.normalizeModId(modIdAliases.resolve(after));
            for (DiscoveredPlugin candidate : plugins.values())
                if (ZombieBuddyRuntime.normalizeModId(candidate.getZombieBuddyMetadata().modId()).equals(modId)
                        && !visiting.contains(candidate.getId())) visit(candidate.getId(), plugins, visiting, visited);
        }
        visiting.remove(id);
        visited.add(id);
        order.add(plugins.get(id));
    }

    void propagateRefusals() {
        boolean changed;
        do {
            changed = false;
            for (var entry : dependencies.entrySet()) {
                if (refusals.containsKey(entry.getKey())) continue;
                for (String required : entry.getValue()) if (refusals.containsKey(required)) {
                    refusals.put(entry.getKey(), "Required Java dependency " + required + " was refused: " + refusals.get(required));
                    changed = true;
                    break;
                }
            }
        } while (changed);
    }

    static boolean gameTarget(String name) {
        return name.startsWith("zombie.") || name.startsWith("se.krka.") || name.startsWith("org.lwjgl.")
                || name.startsWith("org.lwjglx.") || name.startsWith("fmod.");
    }

    static String message(Throwable failure) {
        return failure.getMessage() == null ? failure.toString() : failure.getMessage();
    }
}
