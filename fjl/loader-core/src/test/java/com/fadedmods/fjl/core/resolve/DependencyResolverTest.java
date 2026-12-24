package com.fadedmods.fjl.core.resolve;

import com.fadedmods.fjl.api.FJLVersion;
import com.fadedmods.fjl.api.PluginEnvironment;
import com.fadedmods.fjl.api.PluginManifest;
import com.fadedmods.fjl.core.discovery.DiscoveredPlugin;
import com.fadedmods.fjl.core.log.FJLLoggerImpl;
import org.junit.jupiter.api.Test;

import java.nio.file.Path;
import java.util.List;
import java.util.Map;

import static org.junit.jupiter.api.Assertions.assertEquals;
import static org.junit.jupiter.api.Assertions.assertFalse;
import static org.junit.jupiter.api.Assertions.assertTrue;

class DependencyResolverTest {

    private final DependencyResolver resolver =
            new DependencyResolver(FJLLoggerImpl.bootstrap(false), FJLVersion.parse("0.1.0"));

    private DiscoveredPlugin plugin(String id, Map<String, String> depends) {
        PluginManifest m = new PluginManifest(
                1, id, id, FJLVersion.parse("1.0.0"), "", List.of(),
                PluginEnvironment.BOTH, FJLVersion.parse("0.1.0"),
                List.of("42.20.*"),
                Map.of("common", List.of("x.Y"), "client", List.of(), "server", List.of()),
                Map.of("common", List.of(), "client", List.of(), "server", List.of()),
                depends, Map.of(), List.of(), false, true
        );
        return new DiscoveredPlugin(Path.of(id + ".jar"), m, "abc", "test", false);
    }

    @Test
    void topologicalOrder() {
        DiscoveredPlugin a = plugin("faded.a", Map.of("fjl", ">=0.1.0"));
        DiscoveredPlugin b = plugin("faded.b", Map.of("fjl", ">=0.1.0", "faded.a", ">=1.0.0"));
        DependencyResolver.Result r = resolver.resolve(List.of(b, a));
        assertFalse(r.hasHardErrors());
        assertEquals("faded.a", r.getLoadOrder().get(0).getId());
        assertEquals("faded.b", r.getLoadOrder().get(1).getId());
    }

    @Test
    void detectsCycle() {
        DiscoveredPlugin a = plugin("faded.a", Map.of("fjl", ">=0.1.0", "faded.b", ">=1.0.0"));
        DiscoveredPlugin b = plugin("faded.b", Map.of("fjl", ">=0.1.0", "faded.a", ">=1.0.0"));
        DependencyResolver.Result r = resolver.resolve(List.of(a, b));
        assertTrue(r.hasHardErrors());
        assertTrue(r.getErrors().stream().anyMatch(e -> e.contains("cycle") || e.contains("Cycle")));
    }

    @Test
    void missingDependency() {
        DiscoveredPlugin a = plugin("faded.a", Map.of("fjl", ">=0.1.0", "faded.missing", ">=1.0.0"));
        DependencyResolver.Result r = resolver.resolve(List.of(a));
        assertTrue(r.hasHardErrors());
    }

    @Test
    void duplicateIdRejectedAtDiscoveryLevelNotHere() {
        // Resolver assumes unique ids; discovery handles duplicates
        DiscoveredPlugin a = plugin("faded.a", Map.of("fjl", ">=0.1.0"));
        DependencyResolver.Result r = resolver.resolve(List.of(a));
        assertFalse(r.hasHardErrors());
        assertEquals(1, r.getLoadOrder().size());
    }

    @Test
    void rejectionPropagatesToDependents() {
        DiscoveredPlugin rejected = plugin("faded.rejected",
                Map.of("fjl", ">=0.1.0", "faded.missing", ">=1.0.0"));
        DiscoveredPlugin dependent = plugin("faded.dependent",
                Map.of("fjl", ">=0.1.0", "faded.rejected", ">=1.0.0"));
        DependencyResolver.Result result = resolver.resolve(List.of(dependent, rejected));
        assertTrue(result.hasHardErrors());
        assertTrue(result.getLoadOrder().isEmpty());
        assertTrue(result.getErrors().stream().anyMatch(e -> e.contains("rejected dependency")));
    }

    @Test
    void cycleAndItsDependentsDoNotRemoveIndependentPlugin() {
        DiscoveredPlugin a = plugin("faded.a", Map.of("faded.b", "*"));
        DiscoveredPlugin b = plugin("faded.b", Map.of("faded.a", "*"));
        DiscoveredPlugin dependent = plugin("faded.dependent", Map.of("faded.b", "*"));
        DiscoveredPlugin independent = plugin("faded.independent", Map.of("fjl", ">=0.1.0"));
        DependencyResolver.Result result = resolver.resolve(List.of(a, b, dependent, independent));
        assertEquals(List.of(independent), result.getLoadOrder());
        assertEquals(3, result.getRefusals().size());
        assertTrue(result.getRefusals().get(dependent.getId()).contains("rejected dependency"));
    }

    @Test
    void missingRequiredDependencyLeavesUnrelatedPluginLoadable() {
        DiscoveredPlugin broken = plugin("faded.broken", Map.of("missing.plugin", "*"));
        DiscoveredPlugin unrelated = plugin("faded.unrelated", Map.of());
        DependencyResolver.Result result = resolver.resolve(List.of(broken, unrelated));
        assertTrue(result.hasHardErrors());
        assertEquals(List.of(unrelated), result.getLoadOrder());
        assertTrue(result.getRefusals().get(broken.getId()).contains("missing required dependency"));
    }
}
