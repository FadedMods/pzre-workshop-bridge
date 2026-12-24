package com.fadedmods.fjl.core.compat.zombiebuddy;

import com.fadedmods.fjl.api.FJLLogger;
import com.fadedmods.fjl.core.discovery.DiscoveredPlugin;
import com.fadedmods.fjl.core.enabled.ModIdAliases;
import com.fadedmods.fjl.core.enabled.PluginSelectionSession;
import com.fadedmods.fjl.core.util.HashUtil;
import com.fadedmods.fjl.transform.compat.LegacyGameCalls;
import me.zed_0xff.zombie_buddy.Exposer;
import me.zed_0xff.zombie_buddy.ZombieBuddy;
import net.bytebuddy.ByteBuddy;
import net.bytebuddy.asm.Advice;
import net.bytebuddy.description.method.MethodDescription;
import net.bytebuddy.description.type.TypeDescription;
import net.bytebuddy.dynamic.ClassFileLocator;
import net.bytebuddy.dynamic.DynamicType;
import net.bytebuddy.matcher.ElementMatcher;
import net.bytebuddy.pool.TypePool;
import net.bytebuddy.dynamic.scaffold.TypeValidation;
import org.objectweb.asm.Type;

import java.io.IOException;
import java.lang.instrument.ClassFileTransformer;
import java.lang.instrument.Instrumentation;
import java.lang.management.ManagementFactory;
import java.lang.reflect.InvocationTargetException;
import java.nio.file.Files;
import java.nio.file.Path;
import java.security.ProtectionDomain;
import java.util.*;
import java.util.concurrent.ConcurrentHashMap;
import java.util.jar.JarEntry;
import java.util.jar.JarFile;
import java.util.jar.JarOutputStream;

/** FJL is the sole provider. No upstream agent, Unsafe injector, or live instrumentation API is exposed. */
public final class ZombieBuddyRuntime implements ClassFileTransformer {
    private static volatile ZombieBuddyRuntime instance;
    private final Instrumentation instrumentation;
    private final FJLLogger logger;
    private final Path cache;
    private final boolean provider;
    private final String yieldReason;
    private final PluginSelectionSession selectionSession;
    private final LegacyGameCalls legacyGameCalls;
    private final ModIdAliases modIdAliases;
    private final Map<String, ZombieBuddyJar> checked = new ConcurrentHashMap<>();
    private final Map<String, DiscoveredPlugin> prepared = new LinkedHashMap<>();
    private final Map<String, List<ZombieBuddyJar.PatchSpec>> patches = new ConcurrentHashMap<>();
    private final Map<String, byte[]> classes = new ConcurrentHashMap<>();
    private record ModClass(String pluginId, byte[] original, byte[] converted) {}
    private final Map<String, ModClass> modClasses = new ConcurrentHashMap<>();
    private final Set<String> eligibleModIds = ConcurrentHashMap.newKeySet();
    private final Set<String> started = ConcurrentHashMap.newKeySet();
    private final Set<String> preloaded = ConcurrentHashMap.newKeySet();
    private final Set<String> preloadFailed = ConcurrentHashMap.newKeySet();
    private final Map<String, Boolean> frameworkLua = new ConcurrentHashMap<>();
    private final List<JarFile> openJars = new ArrayList<>();
    private List<DiscoveredPlugin> knownCandidates = List.of();
    private ZombieBuddyAdmission admission;
    private String admissionKey = "";
    private final Set<String> startFailed = ConcurrentHashMap.newKeySet();
    private final Set<String> refusedPluginIds = ConcurrentHashMap.newKeySet();
    private final Map<String, String> statusRefusals = new ConcurrentHashMap<>();
    private ZombieBuddyMenuEligibility menuEligibility;
    private Set<String> menuPermittedIds = Set.of();
    private List<DiscoveredPlugin> selectedCandidates = List.of();
    private final Set<String> quarantinedClasses = ConcurrentHashMap.newKeySet();
    /** Failures from the transformer while this thread is retransforming an already-loaded target. */
    private final ThreadLocal<List<String>> retransformFailures = ThreadLocal.withInitial(ArrayList::new);
    /** Bytes the JVM passed in before a retransform, so a later failure can put that class back. */
    private final Map<String, byte[]> retransformBaseline = new ConcurrentHashMap<>();
    private final ThreadLocal<Boolean> restoringRetransform = ThreadLocal.withInitial(() -> false);

    public ZombieBuddyRuntime(Instrumentation instrumentation, FJLLogger logger, Path loaderHome) {
        this(instrumentation, logger, loaderHome, PluginSelectionSession.INSTANCE);
    }

    public ZombieBuddyRuntime(Instrumentation instrumentation, FJLLogger logger, Path loaderHome,
                              LegacyGameCalls legacyGameCalls) {
        this(instrumentation, logger, loaderHome, legacyGameCalls, ModIdAliases.EMPTY);
    }

    public ZombieBuddyRuntime(Instrumentation instrumentation, FJLLogger logger, Path loaderHome,
                              LegacyGameCalls legacyGameCalls, ModIdAliases modIdAliases) {
        this(instrumentation, logger, loaderHome, PluginSelectionSession.INSTANCE, legacyGameCalls, modIdAliases);
    }

    ZombieBuddyRuntime(Instrumentation instrumentation, FJLLogger logger, Path loaderHome,
                       PluginSelectionSession selectionSession) {
        this(instrumentation, logger, loaderHome, selectionSession, LegacyGameCalls.NONE, ModIdAliases.EMPTY);
    }

    private ZombieBuddyRuntime(Instrumentation instrumentation, FJLLogger logger, Path loaderHome,
                               PluginSelectionSession selectionSession, LegacyGameCalls legacyGameCalls,
                               ModIdAliases modIdAliases) {
        this.instrumentation = instrumentation;
        this.logger = logger;
        this.selectionSession = Objects.requireNonNull(selectionSession);
        this.legacyGameCalls = Objects.requireNonNull(legacyGameCalls);
        this.modIdAliases = Objects.requireNonNull(modIdAliases);
        this.cache = loaderHome.resolve("cache").resolve("zombiebuddy-compat-v1");
        if (instrumentation == null) {
            this.yieldReason = "Instrumentation is unavailable";
        } else if (hasOtherAgent(ManagementFactory.getRuntimeMXBean().getInputArguments())
                || Arrays.stream(instrumentation.getAllLoadedClasses())
                    .anyMatch(type -> type.getName().equals("me.zed_0xff.zombie_buddy.Loader"))) {
            this.yieldReason = "Duplicate Java loader: ZombieBuddy is active. Remove its launch hook and fully restart with FJL alone";
        } else {
            this.yieldReason = null;
        }
        this.provider = yieldReason == null;
        if (provider) installProviderApi();
        else logger.warn("ZombieBuddy compatibility unavailable: " + yieldReason);
    }

    public boolean isProvider() { return provider; }

    /** Why FJL is not providing ZombieBuddy Java in this JVM, or null in provider mode. */
    public String getYieldReason() { return yieldReason; }
    public ClassLoader getClassLoader() { return ClassLoader.getSystemClassLoader(); }

    private void installProviderApi() {
        try (var input = ZombieBuddyRuntime.class.getResourceAsStream("/META-INF/fjl/zombiebuddy-api.jar")) {
            if (input == null) {
                // Unbundled development/test classpaths already contain the compatibility API.
                if (getClassLoader().getResource("me/zed_0xff/zombie_buddy/Exposer.class") != null) return;
                throw new IOException("Embedded ZombieBuddy provider API is missing");
            }
            byte[] payload = input.readAllBytes();
            String digest = java.util.HexFormat.of().formatHex(java.security.MessageDigest.getInstance("SHA-256").digest(payload));
            Files.createDirectories(cache);
            Path jarPath = cache.resolve("provider-api-" + digest + ".jar");
            if (!Files.isRegularFile(jarPath) || !HashUtil.sha256(jarPath).equals(digest)) Files.write(jarPath, payload);
            JarFile apiJar = new JarFile(jarPath.toFile());
            instrumentation.appendToSystemClassLoaderSearch(apiJar);
            openJars.add(apiJar);
        } catch (Exception failure) {
            throw new IllegalStateException("Cannot initialize FJL's ZombieBuddy provider API", failure);
        }
    }

    public void installHooks(List<DiscoveredPlugin> candidates) {
        knownCandidates = List.copyOf(candidates);
        if (!provider) return;
        instance = this;
        instrumentation.addTransformer(new ZombieBuddyGameHooks(logger), true);
        instrumentation.addTransformer(this, true);
        Exposer.exposeClass(ZombieBuddy.class);
        logger.info("FJL providing ZombieBuddy-compatible Java injection (API subset " + ZombieBuddyMetadata.COMPAT_VERSION + ")");
    }

    public void validate(DiscoveredPlugin plugin) throws IOException {
        List<DiscoveredPlugin> set = new ArrayList<>(prepared.values());
        if (set.stream().noneMatch(p -> p.getId().equals(plugin.getId()))) set.add(plugin);
        String refusal = validateSelected(set).get(plugin.getId());
        if (refusal != null) throw new IOException(refusal);
    }

    public synchronized Map<String, String> validateSelected(List<DiscoveredPlugin> selected) {
        selectedCandidates = List.copyOf(selected);
        if (!provider) {
            Map<String, String> refused = new LinkedHashMap<>();
            selected.stream().filter(DiscoveredPlugin::isZombieBuddy)
                    .forEach(p -> refused.put(p.getId(), yieldReason));
            return refused;
        }
        String key = selected.stream().filter(DiscoveredPlugin::isZombieBuddy)
                .map(p -> p.getId() + ":" + p.getSha256()).sorted().collect(java.util.stream.Collectors.joining(";"));
        if (admission == null || !key.equals(admissionKey)) {
            admission = ZombieBuddyAdmission.inspect(selected, knownCandidates, getClassLoader(), legacyGameCalls, modIdAliases);
            admissionKey = key;
            for (DiscoveredPlugin plugin : selected) {
                ZombieBuddyJar jar = admission.jars.get(plugin.getId());
                if (jar != null) checked.put(plugin.getId() + ":" + plugin.getSha256(), jar);
            }
        }
        refreshEligibility();
        return new LinkedHashMap<>(admission.refusals);
    }

    /** Menu previews never publish JARs, patches, classes, or the selected admission graph. */
    public synchronized void configureMenuEligibility(Set<String> policyPermittedIds) {
        menuPermittedIds = Set.copyOf(policyPermittedIds);
        menuEligibility = new ZombieBuddyMenuEligibility(knownCandidates, getClassLoader(), legacyGameCalls, modIdAliases);
        refreshEligibility();
    }

    private void refreshEligibility() {
        eligibleModIds.clear();
        Set<String> blocked = new HashSet<>(refusedPluginIds);
        blocked.addAll(startFailed);
        blocked.addAll(preloadFailed);
        if (admission != null) {
            blocked.addAll(admission.refusals.keySet());
            for (DiscoveredPlugin plugin : admission.order) if (!blocked.contains(plugin.getId()))
                eligibleModIds.add(normalizeModId(plugin.getZombieBuddyMetadata().modId()));
        }
        if (menuEligibility == null || !provider) return;
        for (DiscoveredPlugin plugin : knownCandidates) if (!menuPermittedIds.contains(plugin.getId())) blocked.add(plugin.getId());
        Set<String> selectedOwners = new HashSet<>();
        for (DiscoveredPlugin plugin : selectedCandidates) if (plugin.isZombieBuddy())
            selectedOwners.add(normalizeModId(plugin.getZombieBuddyMetadata().modId()));
        for (String owner : menuEligibility.eligibleModIds(blocked)) if (!selectedOwners.contains(owner)) eligibleModIds.add(owner);
    }

    /** Inspect the complete selected namespace before appending any mod JAR or registering its patches. */
    public Map<String, String> preparationRefusals(List<DiscoveredPlugin> selected) {
        Map<String, String> refused = new LinkedHashMap<>(validateSelected(selected));
        if (!provider) return refused;
        Map<String, String> owners = new LinkedHashMap<>();
        Set<String> loaded = new HashSet<>();
        if (instrumentation != null) for (Class<?> type : instrumentation.getAllLoadedClasses()) loaded.add(type.getName());
        for (DiscoveredPlugin plugin : selected) {
            if (!plugin.isZombieBuddy()) continue;
            if (refused.containsKey(plugin.getId()) || prepared.containsKey(plugin.getId())) continue;
            try {
                ZombieBuddyJar jar = checked.get(plugin.getId() + ":" + plugin.getSha256());
                for (String name : jar.classes.keySet()) {
                    String previous = owners.putIfAbsent(name, plugin.getId());
                    if (previous != null && !previous.equals(plugin.getId())) {
                        String reason = "Java class collision between compatibility mods " + previous + " and " + plugin.getId() + ": " + name;
                        refused.putIfAbsent(previous, reason); refused.putIfAbsent(plugin.getId(), reason);
                    }
                    // Keep checking ownership even when another class in this JAR is refused.
                    try { checkClasspathCopy(plugin, name, jar, loaded); }
                    catch (IOException failure) { refused.putIfAbsent(plugin.getId(), failure.getMessage()); }
                }
                for (var patch : admission.effectivePatches.getOrDefault(plugin.getId(), List.of())) {
                    if (!loaded.contains(patch.targetClass())) continue;
                    // A classpath override such as PZ Optimization can define the target before admission.
                    // Modifiable classes are patched by retransform instead of refusing the whole mod.
                    if (!canRetransform(loadedClass(patch.targetClass()))) {
                        refused.putIfAbsent(plugin.getId(),
                                "@Patch target already loaded and cannot be retransformed; fully restart PZ: " + patch.targetClass());
                    }
                }
            } catch (RuntimeException failure) {
                refused.putIfAbsent(plugin.getId(), failure.getMessage());
            }
        }
        admission.refusals.putAll(refused);
        admission.propagateRefusals();
        refused.putAll(admission.refusals);
        for (DiscoveredPlugin plugin : selected) if (refused.containsKey(plugin.getId())) refuse(plugin);
        return refused;
    }

    public synchronized void refuse(DiscoveredPlugin plugin) {
        if (plugin.isZombieBuddy()) {
            refusedPluginIds.add(plugin.getId());
            refreshEligibility();
        }
    }

    public void refuse(DiscoveredPlugin plugin, String reason) {
        refuse(plugin);
        if (plugin.isZombieBuddy() && reason != null) statusRefusals.put(plugin.getId(), reason);
    }

    /** Resource visibility alone is not a collision: an unloaded copy of this exact mod is recoverable. */
    private boolean checkClasspathCopy(DiscoveredPlugin plugin, String name, ZombieBuddyJar jar, Set<String> loaded) throws IOException {
        String resource = name.replace('.', '/') + ".class";
        if (loaded.contains(name)) {
            throw new IOException("Compatibility mod class already loaded: " + name
                    + " (classpath resource: " + getClassLoader().getResource(resource)
                    + "); remove the earlier Java mod loader/classpath entry and fully restart PZ");
        }
        boolean found = false;
        var resources = getClassLoader().getResources(resource);
        while (resources.hasMoreElements()) {
            var source = resources.nextElement();
            ZombieBuddyClasspathOrigins.check(plugin, source);
            var connection = source.openConnection();
            connection.setUseCaches(false);
            byte[] existing;
            try (var input = connection.getInputStream()) { existing = input.readAllBytes(); }
            if (!Arrays.equals(existing, jar.originalClasses.get(name))
                    && !Arrays.equals(existing, jar.classes.get(name))) {
                throw new IOException("Compatibility mod would shadow an existing game/loader class: " + name
                        + " (different bytecode at " + source
                        + "); remove the stale Java mod copy or conflicting classpath entry and fully restart PZ");
            }
            found = true;
        }
        return found;
    }

    public synchronized void prepare(DiscoveredPlugin plugin) throws Exception {
        List<DiscoveredPlugin> set = new ArrayList<>(prepared.values());
        if (set.stream().noneMatch(p -> p.getId().equals(plugin.getId()))) set.add(plugin);
        String refusal = prepareSelected(set).get(plugin.getId());
        if (refusal != null) throw new IOException(refusal);
    }

    /** Publish the complete admitted set before retransformation or any third-party initializer. */
    public synchronized Map<String, String> prepareSelected(List<DiscoveredPlugin> selected) {
        Map<String, String> failed = new LinkedHashMap<>(preparationRefusals(selected));
        if (!provider) return failed;
        List<DiscoveredPlugin> additions = admission.order.stream()
                .filter(p -> !failed.containsKey(p.getId()) && !prepared.containsKey(p.getId())).toList();
        if (additions.isEmpty()) return failed;
        Map<String, JarFile> archives = new LinkedHashMap<>();
        List<Class<?>> retransform = new ArrayList<>();
        try {
            for (DiscoveredPlugin plugin : additions) {
                if (!HashUtil.sha256(plugin.getJarPath()).equals(plugin.getSha256()))
                    throw new IOException("Java JAR changed before preparation: " + plugin.getId());
                // Define from the original archive, supplying translated bytes in transform().
                // This preserves CodeSource and relative resources used by Viewpoint and other mods.
                archives.put(plugin.getId(), new JarFile(plugin.getJarPath().toFile()));
                for (var patch : admission.effectivePatches.getOrDefault(plugin.getId(), List.of())) {
                    Class<?> loaded = loadedClass(patch.targetClass());
                    if (loaded != null && !retransform.contains(loaded)) retransform.add(loaded);
                }
            }
            for (DiscoveredPlugin plugin : additions) {
                ZombieBuddyJar jar = checked.get(plugin.getId() + ":" + plugin.getSha256());
                for (var entry : jar.classes.entrySet()) modClasses.put(entry.getKey(),
                        new ModClass(plugin.getId(), jar.originalClasses.get(entry.getKey()), entry.getValue()));
                classes.putAll(jar.classes);
                for (var patch : admission.effectivePatches.getOrDefault(plugin.getId(), List.of())) {
                    patches.compute(patch.targetClass(), (name, previous) -> {
                        List<ZombieBuddyJar.PatchSpec> list = new ArrayList<>(previous == null ? List.of() : previous);
                        list.add(patch);
                        return List.copyOf(list);
                    });
                }
            }
            for (DiscoveredPlugin plugin : additions) {
                JarFile archive = archives.get(plugin.getId());
                instrumentation.appendToSystemClassLoaderSearch(archive);
                openJars.add(archive);
                prepared.put(plugin.getId(), plugin);
            }
            if (!retransform.isEmpty()) retransformLoaded(additions.getFirst(), retransform);
            for (DiscoveredPlugin plugin : additions) {
                ZombieBuddyJar jar = checked.get(plugin.getId() + ":" + plugin.getSha256());
                logger.info("Prepared ZombieBuddy Java mod " + plugin.getId() + " ("
                        + admission.effectivePatches.getOrDefault(plugin.getId(), List.of()).size() + " patches; original mod origin preserved)");
                for (String note : admission.notes.getOrDefault(plugin.getId(), List.of())) logger.info(plugin.getId() + ": " + note);
                for (String note : jar.compatibilityNotes) logger.info(plugin.getId() + ": " + note);
                for (String note : plugin.getZombieBuddyMetadata().diagnostics()) logger.warn(plugin.getId() + ": " + note);
            }
        } catch (Throwable failure) {
            for (DiscoveredPlugin plugin : additions) {
                if (openJars.contains(archives.get(plugin.getId())))
                    quarantinedClasses.addAll(checked.get(plugin.getId() + ":" + plugin.getSha256()).classes.keySet());
                rollbackPrepared(plugin, checked.get(plugin.getId() + ":" + plugin.getSha256()));
                refuse(plugin);
                String reason = "Compatibility publication failed; fully restart PZ: " + ZombieBuddyAdmission.message(failure);
                failed.put(plugin.getId(), reason);
                admission.refusals.putIfAbsent(plugin.getId(), reason);
            }
            restoringRetransform.set(true);
            try {
                for (Class<?> type : retransform) {
                    try { instrumentation.retransformClasses(type); }
                    catch (Throwable restore) { logger.error("Could not restore " + type.getName() + "; restart required", restore); }
                }
            } finally { restoringRetransform.set(false); retransformBaseline.clear(); }
        } finally {
            for (JarFile archive : archives.values()) if (!openJars.contains(archive)) {
                try { archive.close(); } catch (IOException ignored) { }
            }
        }
        return failed;
    }

    private void retransformLoaded(DiscoveredPlugin plugin, List<Class<?>> targets) throws Exception {
        try {
            for (Class<?> type : targets) {
                retransformFailures.get().clear();
                logger.info("Retransforming already-loaded @Patch target " + type.getName() + " for " + plugin.getId());
                try {
                    instrumentation.retransformClasses(type);
                    if (!retransformFailures.get().isEmpty())
                        throw new IOException(String.join("; ", retransformFailures.get()));
                } catch (Throwable failure) {
                    // One target's patch stack does not fit the loaded class
                    // (e.g. a bridge skeleton that differs from the stock
                    // shape). That target stays dormant; the rest still apply.
                    logger.warn("Dormant retransform for " + type.getName() + " (" + plugin.getId() + "): "
                            + ZombieBuddyAdmission.message(failure));
                    retransformBaseline.remove(type);
                }
            }
            retransformBaseline.clear();
        } finally {
            retransformFailures.get().clear();
        }
    }

    /** Drop this plugin's registration so a failed retransform cannot leave its patches active. */
    private void rollbackPrepared(DiscoveredPlugin plugin, ZombieBuddyJar jar) {
        prepared.remove(plugin.getId());
        for (String name : jar.classes.keySet()) {
            ModClass modClass = modClasses.get(name);
            if (modClass != null && plugin.getId().equals(modClass.pluginId())) modClasses.remove(name);
            byte[] published = classes.get(name);
            byte[] ours = jar.classes.get(name);
            if (published != null && ours != null && Arrays.equals(published, ours)) classes.remove(name);
        }
        for (var patch : jar.patches) {
            patches.computeIfPresent(patch.targetClass(), (name, list) -> {
                List<ZombieBuddyJar.PatchSpec> kept = new ArrayList<>();
                for (var item : list) if (item != patch) kept.add(item);
                return kept.isEmpty() ? null : List.copyOf(kept);
            });
        }
    }

    private Class<?> loadedClass(String name) {
        if (instrumentation == null || name == null) return null;
        for (Class<?> type : instrumentation.getAllLoadedClasses()) {
            if (name.equals(type.getName())) return type;
        }
        return null;
    }

    private boolean canRetransform(Class<?> type) {
        return type != null && instrumentation != null
                && instrumentation.isRetransformClassesSupported()
                && instrumentation.isModifiableClass(type);
    }

    /** Called after ALL selected transforms are registered, before any ordinary plugin entrypoint.
     * Only prepared (selected, admitted, hash-checked) mods can execute; never persisted upstream lists. */
    public synchronized Map<String,Throwable> startPreloads() {
        Map<String,Throwable> failed=new LinkedHashMap<>();
        if(!provider) return failed;
        for(DiscoveredPlugin plugin:prepared.values()) {
            ZombieBuddyJar jar=checked.get(plugin.getId()+":"+plugin.getSha256());
            if(startFailed.contains(plugin.getId()) || !jar.preload || !preloaded.add(plugin.getId())) continue;
            try {
                if(!HashUtil.sha256(plugin.getJarPath()).equals(plugin.getSha256())) throw new IOException("Preload JAR changed after admission");
                if(jar.hasPreMain) {
                    Class<?> entry=Class.forName(plugin.getZombieBuddyMetadata().packageName()+".PreMain",true,getClassLoader());
                    entry.getMethod("premain",String[].class).invoke(null,(Object)new String[0]);
                }
                logger.info("Preloaded selected ZombieBuddy Java mod "+plugin.getId()+" sha256="+plugin.getSha256());
            } catch(Throwable failure) {
                Throwable cause=failure instanceof InvocationTargetException invocation ? invocation.getCause() : failure;
                preloadFailed.add(plugin.getId());failed.putAll(failWithDependents(plugin.getId(), cause));
                logger.error("ZombieBuddy preload failed; this selection must not enter a world: "+plugin.getId(),cause);
            }
        }
        return failed;
    }

    private Map<String,Throwable> failWithDependents(String id, Throwable cause) {
        selectionSession.recordRuntimeFailure(id);
        Set<String> failed = new LinkedHashSet<>(); failed.add(id);
        boolean changed;
        do {
            changed = false;
            if (admission != null) for (var entry : admission.dependencies.entrySet())
                if (!failed.contains(entry.getKey()) && entry.getValue().stream().anyMatch(failed::contains)) {
                    failed.add(entry.getKey()); changed = true;
                }
        } while (changed);
        Map<String,Throwable> result = new LinkedHashMap<>();
        var engine = com.fadedmods.fjl.core.LoaderEngine.getInstance();
        for (String failedId : failed) {
            Throwable failure = failedId.equals(id) ? cause : new IllegalStateException("Required Java dependency failed: " + id, cause);
            startFailed.add(failedId); started.remove(failedId);
            if (admission != null) admission.refusals.putIfAbsent(failedId,
                    "Runtime initialization failed; fully restart PZ: " + ZombieBuddyAdmission.message(failure));
            DiscoveredPlugin plugin = prepared.get(failedId);
            if (plugin != null) refuse(plugin, "Runtime initialization failed; fully restart PZ: " + ZombieBuddyAdmission.message(failure));
            result.put(failedId, failure);
            if (engine != null) engine.markPluginRuntimeFailed(failedId, failure);
        }
        return result;
    }

    /** Called only with PZ's actual active IDs; unselected candidates can never start here. */
    public synchronized void startMods(Collection<String> activeIds) {
        if (!provider) return;
        Set<String> active = new HashSet<>();
        for (String id : activeIds) active.add(normalizeModId(modIdAliases.resolve(id)));
        Throwable firstFailure = null;
        for (DiscoveredPlugin plugin : prepared.values()) {
            ZombieBuddyMetadata metadata = plugin.getZombieBuddyMetadata();
            if (preloadFailed.contains(plugin.getId()) || startFailed.contains(plugin.getId())
                    || !active.contains(normalizeModId(metadata.modId())) || started.contains(plugin.getId())) continue;
            ZombieBuddyJar jar = checked.get(plugin.getId() + ":" + plugin.getSha256());
            try {
                if (admission != null) for (String required : admission.dependencies.getOrDefault(plugin.getId(), Set.of())) {
                    if (!started.contains(required)) throw new IOException("Required Java dependency has not started for this selection: " + required);
                }
                for (var exposure : jar.luaClasses.entrySet()) {
                    Exposer.exposeClass(Class.forName(exposure.getKey(), true, getClassLoader()), exposure.getValue());
                }
                if (jar.hasMain) {
                    Class<?> main = Class.forName(metadata.packageName() + ".Main", true, getClassLoader());
                    var method = main.getMethod("main", String[].class);
                    if (!java.lang.reflect.Modifier.isStatic(method.getModifiers())) throw new IOException("Main.main must be static");
                    method.invoke(null, (Object) new String[0]);
                }
                Exposer.afterExposeAll();
                started.add(plugin.getId());
                logger.info("Started ZombieBuddy Java mod " + plugin.getId());
            } catch (Throwable failure) {
                Throwable cause = failure instanceof InvocationTargetException invocation ? invocation.getCause() : failure;
                failWithDependents(plugin.getId(), cause);
                logger.error("ZombieBuddy Java mod entrypoint failed: " + plugin.getId(), cause);
                if (firstFailure == null) firstFailure = cause;
            }
        }
        for (DiscoveredPlugin plugin : prepared.values()) if (firstFailure != null
                && active.contains(normalizeModId(plugin.getZombieBuddyMetadata().modId()))
                && (startFailed.contains(plugin.getId()) || preloadFailed.contains(plugin.getId())))
            throw new IllegalStateException("ZombieBuddy Java mod failed; fix the selection and fully restart: " + plugin.getId(), firstFailure);
    }

    @Override public byte[] transform(ClassLoader loader, String name, Class<?> redefined,
                                      ProtectionDomain domain, byte[] bytes) {
        if (!provider || name == null) return null;
        String className = name.replace('/', '.');
        if (quarantinedClasses.contains(className)) return new byte[]{0};
        if (redefined != null && restoringRetransform.get()) {
            byte[] baseline = retransformBaseline.remove(className);
            return baseline == null ? null : baseline.clone();
        }
        ModClass modClass = loader == getClassLoader() ? modClasses.get(className) : null;
        byte[] input = bytes;
        boolean converted = false;
        if (modClass != null) {
            if (Arrays.equals(bytes, modClass.original())) { input = modClass.converted(); converted = true; }
            else if (!Arrays.equals(bytes, modClass.converted())) {
                logger.error("Compatibility class changed after admission for " + modClass.pluginId() + ": " + className);
                return new byte[]{0};
            }
        }
        List<ZombieBuddyJar.PatchSpec> selected = patches.get(className);
        if (selected == null) return converted ? input.clone() : null;
        try {
            if (redefined != null) retransformBaseline.put(className, bytes.clone());
            ClassFileLocator locator = new ClassFileLocator.Compound(new ClassFileLocator.Simple(classes),
                    ClassFileLocator.ForClassLoader.of(loader), ClassFileLocator.ForClassLoader.ofSystemLoader());
            return apply(className, input, selected, locator, true);
        } catch (Throwable failure) {
            if (redefined != null) {
                // The class is already running. Invalid bytes must not replace it; the caller refuses the mod.
                retransformFailures.get().add(className + ": " + failure.getMessage());
                logger.error("ZombieBuddy retransform failed for " + name + "; leaving the loaded class unchanged", failure);
                return null;
            }
            logger.error("ZombieBuddy patch failed for " + name + "; refusing to define an unpatched target", failure);
            // Transformer exceptions are ignored by Instrumentation. Invalid class bytes fail the definition closed.
            return new byte[]{0};
        }
    }

    byte[] apply(String name, byte[] bytes, List<ZombieBuddyJar.PatchSpec> selected,
                         ClassFileLocator dependencies, boolean log) {
        return compilePatches(name,bytes,selected,dependencies,log ? logger : null);
    }

    static byte[] compilePatches(String name, byte[] bytes, List<ZombieBuddyJar.PatchSpec> selected,
                                ClassFileLocator dependencies, FJLLogger logger) {
        ClassFileLocator locator = new ClassFileLocator.Compound(ClassFileLocator.Simple.of(name, bytes), dependencies);
        TypePool pool = TypePool.Default.of(locator);
        TypeDescription target = pool.describe(name).resolve();
        // Mixin's already-verified merged methods carry internal annotations which
        // are not intended to satisfy Java source annotation-target validation.
        // Preserve those methods while retaining our explicit patch/binding checks.
        DynamicType.Builder<?> builder = new ByteBuddy().with(TypeValidation.DISABLED).redefine(target, locator);
        Map<String, String> replacements = new HashMap<>();
        for (var patch : selected) {
            ElementMatcher.Junction<MethodDescription> matcher = new net.bytebuddy.matcher.ElementMatcher.Junction.AbstractBase<>() {
                @Override public boolean matches(MethodDescription method) { return matchesPatch(patch, method); }
            };
            long count = target.getDeclaredMethods().stream().filter(matcher::matches).count();
            if (count == 0) {
                boolean hasMatchingVariant = selected.stream().anyMatch(other -> other != patch && other.methodName().equals(patch.methodName())
                        && target.getDeclaredMethods().stream().anyMatch(method -> matchesPatch(other, method)));
                if (hasMatchingVariant) {
                    if (logger!=null) logger.info("Skipping inactive ZombieBuddy overload variant " + patch.adviceClass());
                    continue;
                }
                throw new IllegalStateException("No matching method for " + patch.adviceClass() + " -> " + name + "#" + patch.methodName());
            }
            if (logger!=null && count > 1) logger.warn("ZombieBuddy fuzzy patch " + patch.adviceClass() + " matches " + count + " overloads");
            if (patch.delegation()) {
                for (var method : target.getDeclaredMethods()) if (matcher.matches(method)) {
                    String key = method.getInternalName() + method.getDescriptor();
                    String previous = replacements.putIfAbsent(key, patch.adviceClass());
                    if (previous != null && !previous.equals(patch.adviceClass()))
                        throw new IllegalStateException("Conflicting method replacements for " + name + "#" + key
                                + ": " + previous + " and " + patch.adviceClass());
                }
                builder = builder.method(matcher).intercept(net.bytebuddy.implementation.MethodDelegation
                        .withDefaultConfiguration().filter(net.bytebuddy.matcher.ElementMatchers.named(patch.methodName()))
                        .to(pool.describe(patch.adviceClass()).resolve()));
            } else {
                builder = builder.visit(Advice.to(pool.describe(patch.adviceClass()).resolve(), locator).on(matcher));
            }
        }
        return builder.make().getBytes();
    }

    static boolean matchesPatch(ZombieBuddyJar.PatchSpec patch, MethodDescription method) {
        if (!method.getInternalName().equals(patch.methodName()) || method.isAbstract() || method.isNative()) return false;
        for (var signature : patch.signatures()) {
            if (signature.allArguments()) return true;
            if (signature.empty()) {
                if (patch.signatures().stream().allMatch(ZombieBuddyJar.Signature::empty)) {
                    return !patch.strict() || method.getParameters().isEmpty();
                }
                continue;
            }
            if (signature.exact() && method.getParameters().size() != signature.arguments().size()) continue;
            boolean match = true;
            for (var binding : signature.arguments()) {
                if (binding.index() >= method.getParameters().size()) { match &= binding.optional(); continue; }
                TypeDescription actual = method.getParameters().get(binding.index()).getType().asErasure();
                String expected = binding.descriptor();
                if (!expected.equals("Ljava/lang/Object;") && !actual.getDescriptor().equals(expected)) {
                    Type type = Type.getType(expected);
                    if (type.getSort() != Type.OBJECT || !actual.isAssignableTo(new TypeDescription.Latent(
                            type.getClassName(), 0, TypeDescription.Generic.OfNonGenericType.ForLoadedType.of(Object.class)))) match = false;
                }
            }
            if (match) return true;
        }
        return false;
    }

    public static boolean hasOtherAgent(List<String> arguments) {
        for (String argument : arguments) {
            String normalized = argument.toLowerCase(Locale.ROOT).replace('\\', '/').replace("\"", "");
            if (normalized.equals("-agentlib:zbnative") || normalized.startsWith("-agentlib:zbnative=")) return true;
            if (normalized.startsWith("-javaagent:") || normalized.startsWith("-agentpath:")) {
                String path = normalized.substring(normalized.indexOf(':') + 1).split("=", 2)[0];
                String leaf = path.substring(path.lastIndexOf('/') + 1);
                if (leaf.equals("zombiebuddy.jar") || leaf.equals("zbnative.dll") || leaf.equals("libzbnative.so")) return true;
                // Renaming the upstream JAR must not allow two providers into one JVM.
                if (normalized.startsWith("-javaagent:")) {
                    String original = argument.substring(argument.indexOf(':') + 1).replace("\"", "").split("=", 2)[0];
                    try (JarFile agent = new JarFile(Path.of(original).toFile())) {
                        var manifest = agent.getManifest();
                        if (manifest != null) for (String key : List.of("Premain-Class", "Agent-Class")) {
                            String entrypoint = manifest.getMainAttributes().getValue(key);
                            if (entrypoint != null && entrypoint.startsWith("me.zed_0xff.zombie_buddy.")) return true;
                        }
                    } catch (IOException | RuntimeException ignored) { }
                }
            }
        }
        return false;
    }

    public static ArrayList<String> filterRequirements(Object mod, ArrayList<String> requirements) {
        ZombieBuddyRuntime runtime = instance;
        if (runtime == null || !runtime.provider || requirements == null) return requirements;
        try {
            String modId = (String) mod.getClass().getMethod("getId").invoke(mod);
            if (!runtime.eligibleModIds.contains(normalizeModId(modId))) return requirements;
            ArrayList<String> filtered = new ArrayList<>(requirements);
            filtered.removeIf(id -> normalizeModId(runtime.modIdAliases.resolve(id)).equalsIgnoreCase("ZombieBuddy"));
            // Discovery only emits this correction for the exact audited movement-fix artifact.
            // Apply the same correction to PZ's own dependency getter, retaining every other item.
            if (runtime.admission != null && runtime.admission.order.stream().anyMatch(p ->
                    normalizeModId(p.getZombieBuddyMetadata().modId()).equals(normalizeModId(modId))
                    && p.getZombieBuddyMetadata().diagnostics().stream().anyMatch(note -> note.startsWith("Corrected audited PZ3D-PATCHES"))))
                filtered.removeIf(id -> id.equals("require=\\ZombieBuddy") || id.equals("require=ZombieBuddy"));
            return filtered;
        } catch (ReflectiveOperationException ignored) { return requirements; }
    }

    public static void onExposeAll() {
        if (instance != null && instance.provider) Exposer.afterExposeAll();
    }

    public static void onLoadMods(List<String> activeMods) {
        ZombieBuddyRuntime runtime = instance;
        if (runtime != null && runtime.provider) runtime.loadModsForGame(activeMods);
    }

    void loadModsForGame(List<String> activeMods) {
        try {
            startMods(activeMods);
            if (selectionSession.hasRuntimeFailure() && !selectionSession.canRecoverToMenu())
                throw new IllegalStateException("ZombieBuddy initialization previously failed; fully restart Project Zomboid");
        } catch (IllegalStateException failure) {
            // Only the client before its first world entry has a recovery menu. Servers
            // and an already-running world retain the original fail-closed behavior.
            if (!selectionSession.hasRuntimeFailure() || !selectionSession.canRecoverToMenu()) throw failure;
            logger.error("ZombieBuddy initialization failed; returning to the menu. Fully restart after fixing the mod selection", failure);
        }
    }

    /** Keep the subscribed framework's installer/updater/options from competing with the provider. */
    public static boolean shouldSkipFrameworkLua(String file) {
        ZombieBuddyRuntime runtime = instance;
        if (runtime == null || !runtime.provider || file == null) return false;
        return runtime.frameworkLua.computeIfAbsent(file, ZombieBuddyRuntime::belongsToFramework);
    }

    static boolean belongsToFramework(String file) {
        try {
            Path path = Path.of(file).toAbsolutePath().normalize();
            if (!path.getFileName().toString().toLowerCase(Locale.ROOT).endsWith(".lua")) return false;
            for (Path directory = path.getParent(); directory != null; directory = directory.getParent()) {
                Map<String, String> info = ZombieBuddyDiscovery.readInfo(directory.resolve("mod.info"));
                String id = info.get("id");
                if (id != null) return normalizeModId(id).equals("ZombieBuddy");
            }
        } catch (IOException | RuntimeException ignored) { }
        return false;
    }

    public static java.lang.invoke.VarHandle resolveVarHandle(String owner, String name, String descriptor) {
        try {
            Class<?> type = Class.forName(owner, false, ClassLoader.getSystemClassLoader());
            java.lang.reflect.Field field = null;
            for (Class<?> cursor = type; cursor != null && field == null; cursor = cursor.getSuperclass()) {
                try { field = cursor.getDeclaredField(name); } catch (NoSuchFieldException ignored) { }
            }
            if (field == null || !field.getType().descriptorString().equals(descriptor)) throw new NoSuchFieldException(owner + "." + name);
            return java.lang.invoke.MethodHandles.privateLookupIn(field.getDeclaringClass(), java.lang.invoke.MethodHandles.lookup()).unreflectVarHandle(field);
        } catch (ReflectiveOperationException failure) {
            throw new IllegalStateException("Cannot resolve ZombieBuddy VarHandle " + owner + "." + name, failure);
        }
    }

    public static List<String> getActiveModIds() {
        ZombieBuddyRuntime runtime = instance;
        if (runtime == null || !runtime.provider) return List.of();
        synchronized (runtime) {
            return runtime.prepared.values().stream().filter(p -> runtime.started.contains(p.getId())
                            && !runtime.statusRefusals.containsKey(p.getId()))
                    .map(p -> p.getZombieBuddyMetadata().modId()).toList();
        }
    }

    public record ModStatus(boolean loaded, String reason) {}

    /** Current JVM state only; no upstream approval or persisted activation is implied. */
    public static Map<String, ModStatus> getModStatuses() {
        ZombieBuddyRuntime runtime = instance;
        if (runtime == null || !runtime.provider) return Map.of();
        synchronized (runtime) {
            Map<String, DiscoveredPlugin> candidates = new LinkedHashMap<>();
            for (DiscoveredPlugin plugin : runtime.knownCandidates) if (plugin.isZombieBuddy()) candidates.put(plugin.getId(), plugin);
            candidates.putAll(runtime.prepared);
            Map<String, ModStatus> statuses = new LinkedHashMap<>();
            for (DiscoveredPlugin plugin : candidates.values()) {
                String reason = runtime.statusRefusals.get(plugin.getId());
                if (reason == null && runtime.admission != null) reason = runtime.admission.refusals.get(plugin.getId());
                boolean loaded = runtime.started.contains(plugin.getId()) && reason == null
                        && !runtime.startFailed.contains(plugin.getId()) && !runtime.preloadFailed.contains(plugin.getId());
                if (!loaded && reason == null) reason = runtime.prepared.containsKey(plugin.getId())
                        ? "Prepared; waiting for the selected mod's Java initialization"
                        : "Not active in this JVM; select the mod and fully restart PZ";
                String owner = normalizeModId(plugin.getZombieBuddyMetadata().modId());
                ModStatus status = new ModStatus(loaded, loaded ? "" : reason);
                statuses.merge(owner, status, (left, right) -> !left.loaded() ? left : right);
            }
            return Map.copyOf(statuses);
        }
    }

    static String normalizeModId(String id) {
        if (id == null) return "";
        String normalized = id.trim();
        while (normalized.startsWith("\\")) normalized = normalized.substring(1);
        return normalized;
    }
}
