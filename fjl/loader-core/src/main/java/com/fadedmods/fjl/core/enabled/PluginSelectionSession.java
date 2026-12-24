package com.fadedmods.fjl.core.enabled;

import com.fadedmods.fjl.api.*;
import com.fadedmods.fjl.core.discovery.DiscoveredPlugin;
import com.fadedmods.fjl.core.discovery.DiscoveryRefusal;
import com.fadedmods.fjl.core.plugin.PluginContainerImpl;
import java.io.IOException;
import java.nio.charset.StandardCharsets;
import java.nio.file.Path;
import java.util.*;
import java.util.function.Supplier;

/** Compares immutable premain Java with a requested game session before world loading. */
public final class PluginSelectionSession {
    public static final PluginSelectionSession INSTANCE = new PluginSelectionSession();
    public record Check(boolean compatible, String message, boolean restartPossible) {}
    private record Evaluation(Check check, Set<String> mods) {}
    @FunctionalInterface interface RestartLauncher { void launch(List<String> command) throws IOException; }
    private final RestartLauncher restartLauncher;
    private EnabledModResolver resolver;
    private Supplier<List<DiscoveredPlugin>> discover;
    private Supplier<List<DiscoveryRefusal>> discoveryRefusals = List::of;
    private Map<String, String> loaded = Map.of();
    private List<PluginContainerImpl> containers = List.of();
    private Path home;
    private FJLEnvironment environment = FJLEnvironment.UNKNOWN;
    private String resumeTarget = "";
    private String resumeMods = "";
    private boolean restartScheduled;
    private boolean zombieBuddyProvided = true;
    private boolean worldLoadingStarted;
    private String runtimeFailure = "";

    public PluginSelectionSession() {
        this(command -> new ProcessBuilder(command).redirectOutput(ProcessBuilder.Redirect.DISCARD)
                .redirectError(ProcessBuilder.Redirect.DISCARD).start());
    }

    PluginSelectionSession(RestartLauncher restartLauncher) { this.restartLauncher = restartLauncher; }

    public synchronized void configure(EnabledModResolver resolver, Supplier<List<DiscoveredPlugin>> discover,
                                       Collection<PluginContainerImpl> containers, Path home, FJLEnvironment environment) {
        configure(resolver, discover, containers, home, environment, List::of);
    }

    public synchronized void configure(EnabledModResolver resolver, Supplier<List<DiscoveredPlugin>> discover,
                                       Collection<PluginContainerImpl> containers, Path home, FJLEnvironment environment,
                                       Supplier<List<DiscoveryRefusal>> discoveryRefusals) {
        configure(resolver, discover, containers, home, environment, discoveryRefusals, true);
    }

    /**
     * @param zombieBuddyProvided retained for caller compatibility; an unavailable provider never
     *                            exempts selected Java from FJL's refusal/restart checks.
     */
    public synchronized void configure(EnabledModResolver resolver, Supplier<List<DiscoveredPlugin>> discover,
                                       Collection<PluginContainerImpl> containers, Path home, FJLEnvironment environment,
                                       Supplier<List<DiscoveryRefusal>> discoveryRefusals, boolean zombieBuddyProvided) {
        this.zombieBuddyProvided = zombieBuddyProvided;
        this.resolver = resolver;
        this.discover = discover;
        this.discoveryRefusals = discoveryRefusals;
        this.home = home;
        this.environment = environment;
        Map<String, String> active = new HashMap<>();
        for (PluginContainerImpl container : containers) {
            if (container.isEnabled() && (container.getState() == PluginState.LOADED
                    || container.getState() == PluginState.ENABLED || container.getState() == PluginState.GAME_READY)) {
                active.put(container.getId(), container.getDiscovered().getSha256());
            }
        }
        loaded = Map.copyOf(active);
        this.containers = List.copyOf(containers);
        resumeTarget = resolver.getStartupRequest() == null ? "" : resolver.getStartupRequest().target();
        resumeMods = resolver.getStartupRequest() == null ? "" : String.join("\n", resolver.getStartupRequest().modIds());
    }

    public synchronized String getResumeMods() { return resumeMods; }

    public synchronized String takeResumeTarget() {
        String target = resumeTarget;
        resumeTarget = "";
        return target;
    }

    public synchronized Check check(String modsText, String target) {
        return evaluate(modsText, target).check();
    }

    /** Only final Java entry guards close recovery; menu previews must not do so. */
    public synchronized Check beginWorldLoading(String modsText, String target) {
        Check check = evaluate(modsText, target).check();
        if (check.compatible()) worldLoadingStarted = true;
        return check;
    }

    /** Initialization may already have installed callbacks or mutated game classes. */
    public synchronized void recordRuntimeFailure(String pluginId) {
        if (runtimeFailure.isEmpty()) runtimeFailure = "Java initialization failed for " + pluginId
                + ". This JVM may contain partial Java changes; fully restart Project Zomboid before loading a world.";
    }

    public synchronized boolean canRecoverToMenu() {
        return resolver != null && environment == FJLEnvironment.CLIENT && !worldLoadingStarted;
    }

    public synchronized boolean hasRuntimeFailure() { return !runtimeFailure.isEmpty(); }

    private Evaluation evaluate(String modsText, String target) {
        if (resolver == null) return new Evaluation(new Check(false,
                "FJL cannot verify Java selection in this session. Check the loader log.", false), Set.of());
        try {
            Set<String> mods = parseModIds(modsText);
            List<DiscoveredPlugin> plugins = discover.get();
            mods = retainLoadedClientMods(resolver.canonicalModIds(mods), target, plugins);
            for (DiscoveryRefusal refusal : discoveryRefusals.get()) {
                if ((refusal.environment() == null || environment.allows(refusal.environment()))
                        && resolver.isRefusalSelected(refusal, mods)) {
                    String owner = refusal.ownerModIds().isEmpty() ? refusal.path().getFileName().toString()
                            : String.join(", ", new TreeSet<>(refusal.ownerModIds()));
                    return new Evaluation(new Check(false, "Java refused for " + owner + ": " + refusal.reason()
                            + ". Fix or disable this mod before loading the save.", false), mods);
                }
            }
            Map<String, PluginContainerImpl> refused = new HashMap<>();
            for (PluginContainerImpl container : containers) {
                if (container.getState() == PluginState.FAILED) refused.put(container.getId(), container);
            }
            Map<String, EnabledModResolver.Decision> decisions = resolver.resolveForMods(plugins, mods);
            Map<String, String> desired = new HashMap<>();
            Map<String, String> names = new HashMap<>();
            for (DiscoveredPlugin plugin : plugins) {
                names.put(plugin.getId(), plugin.getManifest().getName());
                if (decisions.get(plugin.getId()).enabled() && environment.allows(plugin.getManifest().getEnvironment())) {
                    PluginContainerImpl failed = refused.get(plugin.getId());
                    if (failed != null && Objects.equals(failed.getSha256(), plugin.getSha256())) return new Evaluation(new Check(false,
                            "Java refused for " + plugin.getManifest().getName() + ": " + refusalReason(failed)
                                    + ". Fix or disable this mod before loading the save.", false), mods);
                    desired.put(plugin.getId(), plugin.getSha256());
                }
            }
            if (!runtimeFailure.isEmpty()) {
                ModSelectionRequest.validateTarget(target);
                return new Evaluation(new Check(false, runtimeFailure, true), mods);
            }
            if (desired.equals(loaded)) return new Evaluation(new Check(true, "", false), mods);
            ModSelectionRequest.validateTarget(target);
            Set<String> changed = new TreeSet<>();
            Set<String> ids = new HashSet<>(desired.keySet());
            ids.addAll(loaded.keySet());
            for (String id : ids) if (!Objects.equals(desired.get(id), loaded.get(id))) changed.add(names.getOrDefault(id, id));
            return new Evaluation(new Check(false, summarizeChanged(changed), true), mods);
        } catch (RuntimeException failure) {
            return new Evaluation(new Check(false, "FJL could not verify the selected mods: " + failure.getMessage(), false), Set.of());
        }
    }

    /** The server selects shared Java; already running client-only Java belongs to this client. */
    private Set<String> retainLoadedClientMods(Set<String> requested, String target, List<DiscoveredPlugin> plugins) {
        if (environment != FJLEnvironment.CLIENT || !("server".equals(target)
                || target != null && target.startsWith("server|"))) return requested;
        Set<String> loadedClientIds = new HashSet<>();
        for (PluginContainerImpl container : containers) {
            if (loaded.containsKey(container.getId()) && container.getEnvironment() == PluginEnvironment.CLIENT)
                loadedClientIds.add(container.getId());
        }
        Map<String, Set<String>> ownerIds = new LinkedHashMap<>();
        Set<String> possible = new LinkedHashSet<>(requested);
        for (DiscoveredPlugin plugin : plugins) {
            if (loadedClientIds.contains(plugin.getId()) && plugin.getManifest().getEnvironment() == PluginEnvironment.CLIENT) {
                Set<String> owners = resolver.resolveOwningModIds(plugin);
                ownerIds.put(plugin.getId(), owners);
                possible.addAll(owners);
            }
        }
        if (ownerIds.isEmpty()) return requested;
        Map<String, EnabledModResolver.Decision> policy = resolver.resolveForMods(plugins, possible);
        Set<String> retained = new LinkedHashSet<>();
        ownerIds.forEach((id, owners) -> {
            if (policy.get(id).enabled()) retained.addAll(owners);
        });
        // A PZ owner may contain more than one Java JAR. Retaining its client JAR must
        // never silently add another, previously unselected or shared/server JAR.
        Map<String, EnabledModResolver.Decision> requestedPolicy = resolver.resolveForMods(plugins, requested);
        for (DiscoveredPlugin plugin : plugins) {
            if ((!loadedClientIds.contains(plugin.getId()) || plugin.getManifest().getEnvironment() != PluginEnvironment.CLIENT)
                    && policy.get(plugin.getId()).enabled() && !requestedPolicy.get(plugin.getId()).enabled()) {
                Set<String> sharedOwners = new HashSet<>();
                resolver.resolveOwningModIds(plugin).forEach(id -> sharedOwners.add(EnabledModResolver.normalizeModId(id)));
                retained.removeIf(id -> sharedOwners.contains(EnabledModResolver.normalizeModId(id)));
            }
        }
        Set<String> effective = new LinkedHashSet<>(requested);
        effective.addAll(retained);
        return Collections.unmodifiableSet(effective);
    }

    /** Bounded so a large changed set can never overflow the client restart notice. */
    static String summarizeChanged(Set<String> changed) {
        StringBuilder result = new StringBuilder("Restart to activate Java for: ");
        List<String> names = new ArrayList<>(changed);
        int shown = 0;
        for (String name : names) {
            String entry = shown == 0 ? name : ", " + name;
            if (shown > 0 && result.length() + entry.length() > 320) break;
            result.append(entry);
            shown++;
        }
        if (shown < names.size()) result.append(" and ").append(names.size() - shown).append(" more");
        return result.toString();
    }

    private static String refusalReason(PluginContainerImpl plugin) {
        String reason = plugin.getSkipReason();
        if (reason == null || reason.isBlank()) return "Plugin initialization failed; see fjl-latest.log";
        reason = reason.replaceAll("[\\r\\n\\t]+", " ").trim();
        return reason.length() <= 1024 ? reason : reason.substring(0, 1024) + "... (see fjl-latest.log)";
    }

    public synchronized Check scheduleRestart(String modsText, String target) {
        Evaluation selection = evaluate(modsText, target);
        Check check = selection.check();
        if (check.compatible()) {
            return new Check(false, "Java already matches this selection; no restart was scheduled.", false);
        }
        if (!check.restartPossible()) return check;
        if (environment != FJLEnvironment.CLIENT || restartScheduled) {
            return new Check(false, "Restart is unavailable or already scheduled.", false);
        }
        try {
            ModSelectionRequest.write(home, resolver.getProfileName(), selection.mods(), target);
            restartLauncher.launch(restartCommand(ProcessHandle.current().pid(), target));
            restartScheduled = true;
            return new Check(true, "Restart scheduled through Steam.", false);
        } catch (IOException failure) {
            try { ModSelectionRequest.clear(home); } catch (IOException ignored) {}
            return new Check(false, "Could not schedule Steam restart: " + failure.getMessage(), false);
        }
    }

    static List<String> restartCommand(long pid, String target) {
        ModSelectionRequest.validateTarget(target);
        String uri = target.startsWith("server|") ? "steam://connect/" + target.substring(7) : "steam://rungameid/108600";
        String os = System.getProperty("os.name", "").toLowerCase(Locale.ROOT);
        if (os.contains("win")) {
            String script = "Wait-Process -Id " + pid + " -ErrorAction SilentlyContinue; "
                    + "Start-Sleep -Milliseconds 1500; Start-Process '" + uri + "'";
            return List.of("powershell.exe", "-NoProfile", "-NonInteractive", "-WindowStyle", "Hidden", "-EncodedCommand",
                    Base64.getEncoder().encodeToString(script.getBytes(StandardCharsets.UTF_16LE)));
        }
        return List.of("/bin/sh", "-c", "while kill -0 " + pid + " 2>/dev/null; do sleep 1; done; sleep 2; "
                + (os.contains("mac") ? "open" : "xdg-open") + " '" + uri + "'");
    }

    static Set<String> parseModIds(String text) {
        if (text == null || text.length() > 256 * 1024) throw new IllegalArgumentException("Invalid mod list");
        Set<String> ids = new LinkedHashSet<>();
        for (String id : text.split("\\n")) if (!id.isBlank()) ids.add(id.trim());
        ModSelectionRequest.validateIds(ids);
        return ids;
    }
}
