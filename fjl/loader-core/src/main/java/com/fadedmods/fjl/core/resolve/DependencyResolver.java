package com.fadedmods.fjl.core.resolve;

import com.fadedmods.fjl.api.FJLLogger;
import com.fadedmods.fjl.api.FJLVersion;
import com.fadedmods.fjl.api.LoaderConstants;
import com.fadedmods.fjl.api.PluginManifest;
import com.fadedmods.fjl.api.VersionConstraint;
import com.fadedmods.fjl.core.discovery.DiscoveredPlugin;

import java.util.ArrayDeque;
import java.util.ArrayList;
import java.util.Collections;
import java.util.HashMap;
import java.util.HashSet;
import java.util.LinkedHashMap;
import java.util.List;
import java.util.Map;
import java.util.Queue;
import java.util.Set;

/**
 * Validates dependencies, detects cycles, and produces a topological load order.
 */
public final class DependencyResolver {

    public static final class Result {
        private final List<DiscoveredPlugin> loadOrder;
        private final List<String> errors;
        private final List<String> skipped;
        private final Map<String, String> refusals;

        public Result(List<DiscoveredPlugin> loadOrder, List<String> errors, List<String> skipped) {
            this(loadOrder, errors, skipped, Map.of());
        }

        public Result(List<DiscoveredPlugin> loadOrder, List<String> errors, List<String> skipped,
                      Map<String, String> refusals) {
            this.loadOrder = List.copyOf(loadOrder);
            this.errors = List.copyOf(errors);
            this.skipped = List.copyOf(skipped);
            this.refusals = Map.copyOf(refusals);
        }

        public List<DiscoveredPlugin> getLoadOrder() {
            return loadOrder;
        }

        public List<String> getErrors() {
            return errors;
        }

        public List<String> getSkipped() {
            return skipped;
        }

        public boolean hasHardErrors() {
            return !errors.isEmpty();
        }

        public Map<String, String> getRefusals() {
            return refusals;
        }
    }

    private final FJLLogger logger;
    private final FJLVersion loaderVersion;

    public DependencyResolver(FJLLogger logger, FJLVersion loaderVersion) {
        this.logger = logger;
        this.loaderVersion = loaderVersion;
    }

    public Result resolve(List<DiscoveredPlugin> candidates) {
        Map<String, DiscoveredPlugin> byId = new LinkedHashMap<>();
        for (DiscoveredPlugin p : candidates) {
            byId.put(p.getId(), p);
        }

        List<String> errors = new ArrayList<>();
        List<String> skipped = new ArrayList<>();
        Set<String> rejected = new HashSet<>();
        Map<String, String> refusals = new LinkedHashMap<>();

        // Validate loader version and hard deps first
        for (DiscoveredPlugin p : candidates) {
            PluginManifest m = p.getManifest();
            if (loaderVersion.compareTo(m.getMinimumLoaderVersion()) < 0) {
                String msg = "Plugin " + p.getId() + " requires FJL >= " + m.getMinimumLoaderVersion()
                        + " but loader is " + loaderVersion;
                if (m.isRequired()) {
                    errors.add(msg);
                } else {
                    skipped.add(msg);
                }
                rejected.add(p.getId());
                refusals.putIfAbsent(p.getId(), msg);
                continue;
            }

            for (Map.Entry<String, String> dep : m.getDepends().entrySet()) {
                String depId = dep.getKey();
                String constraint = dep.getValue();
                if (LoaderConstants.FJL_DEPENDENCY_ID.equals(depId)) {
                    if (!VersionConstraint.parse(constraint).matches(loaderVersion)) {
                        String msg = "Plugin " + p.getId() + " requires fjl " + constraint
                                + " but loader is " + loaderVersion;
                        if (m.isRequired()) {
                            errors.add(msg);
                        } else {
                            skipped.add(msg);
                        }
                        rejected.add(p.getId());
                        refusals.putIfAbsent(p.getId(), msg);
                    }
                    continue;
                }
                DiscoveredPlugin depPlugin = byId.get(depId);
                if (depPlugin == null) {
                    String msg = "Plugin " + p.getId() + " missing required dependency " + depId + " " + constraint;
                    if (m.isRequired()) {
                        errors.add(msg);
                    } else {
                        skipped.add(msg);
                    }
                    rejected.add(p.getId());
                    refusals.putIfAbsent(p.getId(), msg);
                    continue;
                }
                if (!VersionConstraint.parse(constraint).matches(depPlugin.getManifest().getVersion())) {
                    String msg = "Plugin " + p.getId() + " requires " + depId + " " + constraint
                            + " but found " + depPlugin.getManifest().getVersion();
                    if (m.isRequired()) {
                        errors.add(msg);
                    } else {
                        skipped.add(msg);
                    }
                    rejected.add(p.getId());
                    refusals.putIfAbsent(p.getId(), msg);
                }
            }

        }

        // Propagate rejected hard dependencies. A dependent cannot become loadable merely
        // because its dependency was present during discovery but failed validation.
        boolean changed;
        do {
            changed = false;
            for (DiscoveredPlugin p : candidates) {
                if (rejected.contains(p.getId())) {
                    continue;
                }
                for (String depId : p.getManifest().getDepends().keySet()) {
                    if (LoaderConstants.FJL_DEPENDENCY_ID.equals(depId) || !rejected.contains(depId)) {
                        continue;
                    }
                    String msg = "Plugin " + p.getId() + " requires rejected dependency " + depId;
                    if (p.getManifest().isRequired()) {
                        errors.add(msg);
                    } else {
                        skipped.add(msg);
                    }
                    rejected.add(p.getId());
                    refusals.putIfAbsent(p.getId(), msg);
                    changed = true;
                    break;
                }
            }
        } while (changed);

        // Conflicts only matter between plugins which otherwise remain loadable.
        for (DiscoveredPlugin p : candidates) {
            if (rejected.contains(p.getId())) {
                continue;
            }
            for (String conflict : p.getManifest().getConflicts()) {
                if (byId.containsKey(conflict) && !rejected.contains(conflict)) {
                    String msg = "Plugin " + p.getId() + " conflicts with " + conflict;
                    if (p.getManifest().isRequired()) {
                        errors.add(msg);
                    } else {
                        skipped.add(msg);
                    }
                    rejected.add(p.getId());
                    refusals.putIfAbsent(p.getId(), msg);
                    break;
                }
            }
        }

        Map<String, DiscoveredPlugin> remaining = new LinkedHashMap<>();
        for (DiscoveredPlugin p : candidates) {
            if (!rejected.contains(p.getId())) {
                remaining.put(p.getId(), p);
            }
        }

        // A cycle or conflict invalidates its dependent closure, not unrelated plugins.
        List<String> cycle;
        while ((cycle = findCycle(remaining)) != null) {
            String msg = "Dependency cycle detected: " + String.join(" -> ", cycle);
            errors.add(msg);
            for (String id : cycle) {
                rejected.add(id);
                refusals.putIfAbsent(id, msg);
                remaining.remove(id);
            }
        }
        do {
            changed = false;
            for (DiscoveredPlugin p : List.copyOf(remaining.values())) {
                for (String dependency : p.getManifest().getDepends().keySet()) {
                    if (LoaderConstants.FJL_DEPENDENCY_ID.equals(dependency) || !rejected.contains(dependency)) {
                        continue;
                    }
                    String msg = "Plugin " + p.getId() + " requires rejected dependency " + dependency;
                    if (p.getManifest().isRequired()) {
                        errors.add(msg);
                    } else {
                        skipped.add(msg);
                    }
                    refusals.putIfAbsent(p.getId(), msg);
                    rejected.add(p.getId());
                    remaining.remove(p.getId());
                    changed = true;
                    break;
                }
            }
        } while (changed);

        List<DiscoveredPlugin> order = topologicalSort(remaining);
        for (String msg : errors) {
            logger.error(msg);
        }
        for (String msg : skipped) {
            logger.warn("Skipping plugin: " + msg);
        }
        return new Result(order, errors, skipped, refusals);
    }

    private List<String> findCycle(Map<String, DiscoveredPlugin> graph) {
        Set<String> visiting = new HashSet<>();
        Set<String> visited = new HashSet<>();
        List<String> stack = new ArrayList<>();
        for (String id : graph.keySet()) {
            List<String> cycle = dfsCycle(id, graph, visiting, visited, stack);
            if (cycle != null) {
                return cycle;
            }
        }
        return null;
    }

    private List<String> dfsCycle(
            String id,
            Map<String, DiscoveredPlugin> graph,
            Set<String> visiting,
            Set<String> visited,
            List<String> stack
    ) {
        if (visited.contains(id)) {
            return null;
        }
        if (visiting.contains(id)) {
            int idx = stack.indexOf(id);
            List<String> cycle = new ArrayList<>(stack.subList(idx, stack.size()));
            cycle.add(id);
            return cycle;
        }
        visiting.add(id);
        stack.add(id);
        DiscoveredPlugin p = graph.get(id);
        if (p != null) {
            for (String dep : p.getManifest().getDepends().keySet()) {
                if (LoaderConstants.FJL_DEPENDENCY_ID.equals(dep)) {
                    continue;
                }
                if (graph.containsKey(dep)) {
                    List<String> cycle = dfsCycle(dep, graph, visiting, visited, stack);
                    if (cycle != null) {
                        return cycle;
                    }
                }
            }
        }
        stack.remove(stack.size() - 1);
        visiting.remove(id);
        visited.add(id);
        return null;
    }

    private List<DiscoveredPlugin> topologicalSort(Map<String, DiscoveredPlugin> graph) {
        Map<String, Integer> indegree = new HashMap<>();
        Map<String, List<String>> dependents = new HashMap<>();
        for (String id : graph.keySet()) {
            indegree.put(id, 0);
            dependents.put(id, new ArrayList<>());
        }
        for (DiscoveredPlugin p : graph.values()) {
            for (String dep : p.getManifest().getDepends().keySet()) {
                if (LoaderConstants.FJL_DEPENDENCY_ID.equals(dep)) {
                    continue;
                }
                if (graph.containsKey(dep)) {
                    indegree.merge(p.getId(), 1, Integer::sum);
                    dependents.get(dep).add(p.getId());
                }
            }
        }
        Queue<String> q = new ArrayDeque<>();
        for (Map.Entry<String, Integer> e : indegree.entrySet()) {
            if (e.getValue() == 0) {
                q.add(e.getKey());
            }
        }
        List<DiscoveredPlugin> order = new ArrayList<>();
        while (!q.isEmpty()) {
            // Deterministic: sort ready set
            List<String> ready = new ArrayList<>();
            while (!q.isEmpty()) {
                ready.add(q.poll());
            }
            Collections.sort(ready);
            for (String id : ready) {
                order.add(graph.get(id));
                for (String dep : dependents.get(id)) {
                    int n = indegree.merge(dep, -1, Integer::sum);
                    if (n == 0) {
                        q.add(dep);
                    }
                }
            }
        }
        if (order.size() != graph.size()) {
            logger.error("Topological sort incomplete — residual cycle?");
        }
        return order;
    }
}
