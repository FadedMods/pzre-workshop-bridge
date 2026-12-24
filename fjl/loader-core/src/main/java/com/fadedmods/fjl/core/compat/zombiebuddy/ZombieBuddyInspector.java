package com.fadedmods.fjl.core.compat.zombiebuddy;

import com.fadedmods.fjl.core.discovery.DiscoveredPlugin;
import com.fadedmods.fjl.core.enabled.ModIdAliases;
import com.fadedmods.fjl.transform.compat.LegacyGameCalls;
import java.io.IOException;
import java.util.*;

/** Offline admission only: never defines mod/game classes, attaches instrumentation or runs entrypoints. */
public final class ZombieBuddyInspector {
    private ZombieBuddyInspector() {}
    public static Map<String,Object> inspect(DiscoveredPlugin plugin,ClassLoader resources) throws IOException {
        Map<String,Object> result = inspectSelected(List.of(plugin), resources);
        Map<?,?> refusals = (Map<?,?>) result.get("refusals");
        if (refusals.containsKey(plugin.getId())) throw new IOException(String.valueOf(refusals.get(plugin.getId())));
        @SuppressWarnings("unchecked") Map<String,Object> report = (Map<String,Object>) ((Map<?,?>) result.get("plugins")).get(plugin.getId());
        return report;
    }

    /** All inputs share one owner/dependency/target catalog, exactly as at runtime admission. */
    public static Map<String,Object> inspectSelected(List<DiscoveredPlugin> selected, ClassLoader resources) {
        return inspectSelected(selected, resources, LegacyGameCalls.NONE);
    }

    public static Map<String,Object> inspectSelected(List<DiscoveredPlugin> selected, ClassLoader resources,
                                                     LegacyGameCalls legacyGameCalls) {
        return inspectSelected(selected, resources, legacyGameCalls, ModIdAliases.EMPTY);
    }

    public static Map<String,Object> inspectSelected(List<DiscoveredPlugin> selected, ClassLoader resources,
                                                     LegacyGameCalls legacyGameCalls, ModIdAliases modIdAliases) {
        ZombieBuddyAdmission plan = ZombieBuddyAdmission.inspect(selected, selected, resources, legacyGameCalls, modIdAliases);
        Map<String,Object> reports = new LinkedHashMap<>();
        for (DiscoveredPlugin plugin : selected) {
            if (!plugin.isZombieBuddy()) continue;
            ZombieBuddyJar jar = plan.jars.get(plugin.getId());
            if (jar == null) continue;
            List<Map<String,Object>> copies = new ArrayList<>();
            try {
                for (var entry : jar.classes.entrySet()) {
                    var locations = resources.getResources(entry.getKey().replace('.', '/') + ".class");
                    while (locations.hasMoreElements()) {
                        var origin = locations.nextElement(); byte[] bytes;
                        ZombieBuddyClasspathOrigins.check(plugin, origin);
                        try (var input = origin.openStream()) { bytes = input.readNBytes(16 * 1024 * 1024 + 1); }
                        boolean identical = Arrays.equals(bytes, entry.getValue()) || Arrays.equals(bytes, jar.originalClasses.get(entry.getKey()));
                        copies.add(Map.of("class", entry.getKey(), "origin", origin.toString(), "identical", identical));
                        if (!identical) throw new IOException("Class conflict: " + entry.getKey() + " supplied by " + origin);
                    }
                }
            } catch (IOException failure) { plan.refusals.putIfAbsent(plugin.getId(), failure.getMessage()); }
            List<Map<String,Object>> patches = new ArrayList<>();
            for (var patch : plan.effectivePatches.getOrDefault(plugin.getId(), List.of()))
                patches.add(Map.of("advice", patch.adviceClass(), "target", patch.targetClass(), "method", patch.methodName(), "strict", patch.strict()));
            List<String> notes = new ArrayList<>(plugin.getZombieBuddyMetadata().diagnostics());
            notes.addAll(jar.compatibilityNotes);
            notes.addAll(plan.notes.getOrDefault(plugin.getId(), List.of()));
            Map<String,Object> report = new LinkedHashMap<>();
            report.put("classes", List.copyOf(jar.classes.keySet())); report.put("patches", patches);
            report.put("patchCount", patches.size()); report.put("classpathCopies", copies);
            report.put("main", jar.hasMain); report.put("preload", jar.preload); report.put("preMain", jar.hasPreMain);
            report.put("dependencies", plan.dependencies.getOrDefault(plugin.getId(), Set.of()));
            report.put("notes", notes); report.put("profile", jar.profile);
            reports.put(plugin.getId(), report);
        }
        plan.propagateRefusals();
        return Map.of("plugins", reports, "refusals", new LinkedHashMap<>(plan.refusals),
                "loadOrder", plan.order.stream().filter(p -> !plan.refusals.containsKey(p.getId())).map(DiscoveredPlugin::getId).toList());
    }
}
