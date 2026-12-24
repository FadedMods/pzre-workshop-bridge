package com.fadedmods.fjl.core.discovery;

import com.fadedmods.fjl.api.FJLLogger;
import com.fadedmods.fjl.api.PluginManifest;
import com.fadedmods.fjl.api.PluginEnvironment;
import com.fadedmods.fjl.core.manifest.ManifestValidationException;
import com.fadedmods.fjl.core.manifest.PluginManifestParser;
import com.fadedmods.fjl.core.scan.ProtectedPackageScanner;
import com.fadedmods.fjl.core.util.HashUtil;
import com.fadedmods.fjl.core.compat.zombiebuddy.ZombieBuddyDiscovery;
import com.fadedmods.fjl.core.enabled.EnabledModResolver;
import com.fadedmods.fjl.core.enabled.ModIdAliases;

import java.io.IOException;
import java.nio.file.DirectoryStream;
import java.nio.file.Files;
import java.nio.file.Path;
import java.util.ArrayList;
import java.util.HashSet;
import java.util.LinkedHashMap;
import java.util.LinkedHashSet;
import java.util.List;
import java.util.Map;
import java.util.Set;
import java.util.stream.Stream;

/**
 * Discovers plugin JARs under local/Workshop mods and the standalone plugin directory.
 */
public final class PluginDiscovery {

    private final FJLLogger logger;
    private final PluginManifestParser parser;
    private final ProtectedPackageScanner packageScanner;
    private final String gameVersion;
    private final boolean readModIdAliases;
    private final List<DiscoveryRefusal> refusals = new ArrayList<>();
    private final Set<Path> modRoots = new LinkedHashSet<>();
    private ModIdAliases modIdAliases = ModIdAliases.EMPTY;

    public PluginDiscovery(FJLLogger logger) {
        this(logger, "42");
    }

    public PluginDiscovery(FJLLogger logger, String gameVersion) {
        this(logger, gameVersion, false);
    }

    public PluginDiscovery(FJLLogger logger, String gameVersion, boolean readModIdAliases) {
        this.logger = logger;
        this.gameVersion = gameVersion;
        this.readModIdAliases = readModIdAliases;
        this.parser = new PluginManifestParser();
        this.packageScanner = new ProtectedPackageScanner();
    }

    public List<DiscoveredPlugin> discover(Path modsDir, Path standalonePluginsDir, List<Path> extraDirs) {
        return discover(modsDir, standalonePluginsDir, extraDirs, null, List.of());
    }

    public synchronized List<DiscoveredPlugin> discover(
            Path modsDir,
            Path standalonePluginsDir,
            List<Path> extraDirs,
            Path gameRoot,
            List<Path> configuredWorkshopDirs
    ) {
        refusals.clear();
        modRoots.clear();
        Map<String, DiscoveredPlugin> byId = new LinkedHashMap<>();
        Set<String> duplicateIds = new HashSet<>();

        if (standalonePluginsDir != null && Files.isDirectory(standalonePluginsDir)) {
            scanJarDirectory(standalonePluginsDir, "standalone:" + standalonePluginsDir, true, byId, duplicateIds);
        }

        if (modsDir != null && Files.isDirectory(modsDir)) {
            try (DirectoryStream<Path> mods = Files.newDirectoryStream(modsDir)) {
                for (Path modDir : mods) {
                    if (!Files.isDirectory(modDir) || isBackupLikeModDirectory(modDir)) {
                        continue;
                    }
                    if (readModIdAliases) modRoots.add(modDir);
                    scanModJavaDir(modDir.resolve("42").resolve("java"), "mod42:" + modDir.getFileName(), byId, duplicateIds);
                    scanModJavaDir(modDir.resolve("common").resolve("java"), "modCommon:" + modDir.getFileName(), byId, duplicateIds);
                    scanZombieBuddy(modDir, "mod:" + modDir.getFileName(), byId, duplicateIds);
                }
            } catch (IOException e) {
                logger.error("Failed to scan mods directory " + modsDir, e);
            }
        }

        for (Path workshopRoot : locateWorkshopContentRoots(gameRoot, configuredWorkshopDirs)) {
            scanWorkshopContentRoot(workshopRoot, byId, duplicateIds);
        }

        if (extraDirs != null) {
            for (Path extra : extraDirs) {
                if (extra != null && Files.isDirectory(extra)) {
                    scanJarDirectory(extra, "extra:" + extra, false, byId, duplicateIds);
                }
            }
        }

        if (readModIdAliases) modIdAliases = ModIdAliases.read(modRoots, gameVersion, logger);
        return new ArrayList<>(byId.values());
    }

    public synchronized List<DiscoveryRefusal> getRefusals() {
        return List.copyOf(refusals);
    }

    public synchronized ModIdAliases getModIdAliases() { return modIdAliases; }

    private void scanWorkshopContentRoot(Path workshopRoot, Map<String, DiscoveredPlugin> byId,
                                         Set<String> duplicateIds) {
        logger.info("Scanning Project Zomboid Workshop content under " + workshopRoot);
        try (Stream<Path> items = Files.list(workshopRoot)) {
            items.filter(Files::isDirectory).sorted().forEach(item -> {
                String itemId = item.getFileName().toString();
                Path mods = item.resolve("mods");
                if (Files.isDirectory(mods)) {
                    try (Stream<Path> modRoots = Files.list(mods)) {
                        modRoots.filter(Files::isDirectory).sorted()
                                .forEach(modRoot -> scanWorkshopModRoot(itemId, modRoot, byId, duplicateIds));
                    } catch (IOException e) {
                        logger.error("Failed to list Workshop item mods " + mods, e);
                    }
                }

                // Accept the same hybrid layout directly under an item for hosts that flatten
                // Workshop downloads instead of retaining the standard item/mods/<mod> directory.
                scanWorkshopModRoot(itemId, item, byId, duplicateIds);
            });
        } catch (IOException e) {
            logger.error("Failed to scan Workshop content directory " + workshopRoot, e);
        }
    }

    private void scanWorkshopModRoot(String itemId, Path modRoot, Map<String, DiscoveredPlugin> byId,
                                     Set<String> duplicateIds) {
        if (readModIdAliases) modRoots.add(modRoot);
        String modName = modRoot.getFileName().toString();
        scanModJavaDir(modRoot.resolve("42").resolve("java"),
                "workshop42:" + itemId + "/" + modName, byId, duplicateIds);
        scanModJavaDir(modRoot.resolve("common").resolve("java"),
                "workshopCommon:" + itemId + "/" + modName, byId, duplicateIds);
        scanZombieBuddy(modRoot, "workshop:" + itemId + "/" + modName, byId, duplicateIds);
    }

    private void scanZombieBuddy(Path modRoot, String source, Map<String, DiscoveredPlugin> byId,
                                  Set<String> duplicateIds) {
        try {
            DiscoveredPlugin candidate = ZombieBuddyDiscovery.discover(modRoot, source, gameVersion);
            if (candidate == null) return;
            candidate.getZombieBuddyMetadata().diagnostics().forEach(logger::warn);
            // A declared ZombieBuddy JAR may legitimately live in 42/java. Its absent FJL
            // manifest is no longer a rejection once the second discovery format owns it.
            refusals.removeIf(refusal -> refusal.path().toAbsolutePath().normalize().equals(candidate.getJarPath().toAbsolutePath().normalize())
                    && refusal.pluginId().isEmpty() && refusal.reason().startsWith("Invalid plugin manifest:"));
            if (duplicateIds.contains(candidate.getId())) {
                recordRefusal(candidate, "Conflicting duplicate Java plugin ID " + candidate.getId());
                return;
            }
            // A dual-format JAR belongs to the native FJL path exactly once.
            if (byId.values().stream().anyMatch(p -> p.getJarPath().equals(candidate.getJarPath()))) return;
            DiscoveredPlugin existing = byId.get(candidate.getId());
            if (existing != null) {
                if (existing.isZombieBuddy() && existing.getSha256().equals(candidate.getSha256())
                        && existing.getZombieBuddyMetadata().modId().equals(candidate.getZombieBuddyMetadata().modId())) {
                    existing.addEquivalentJarPath(candidate.getJarPath());
                } else {
                    String reason = "Conflicting duplicate ZombieBuddy plugin ID " + candidate.getId();
                    recordRefusal(existing, reason);
                    recordRefusal(candidate, reason);
                    byId.remove(candidate.getId());
                    duplicateIds.add(candidate.getId());
                    logger.error("Rejecting conflicting ZombieBuddy plugin id " + candidate.getId());
                }
                return;
            }
            byId.put(candidate.getId(), candidate);
            logger.info("Discovered ZombieBuddy-compatible candidate " + candidate.getId() + " from " + source);
        } catch (Exception failure) {
            logger.error("Cannot discover ZombieBuddy Java mod under " + modRoot + ": " + failure.getMessage());
            Path selected = null;
            try { selected = ZombieBuddyDiscovery.selectVersionDirectory(modRoot, gameVersion); }
            catch (IOException ignored) { /* Owner-folder fallback still retains this refusal. */ }
            Path ownerPath = (selected == null ? modRoot.resolve("common") : selected)
                    .resolve("media/java/_rejected_.jar");
            refusals.add(new DiscoveryRefusal(ownerPath, readRefusalOwners(Set.of(ownerPath)), "", false, null,
                    "ZombieBuddy discovery failed: " + failure.getMessage(), true));
        }
    }

    static List<Path> locateWorkshopContentRoots(Path gameRoot, List<Path> configuredWorkshopDirs) {
        Set<Path> candidates = new LinkedHashSet<>();
        if (gameRoot != null) {
            Path cursor = gameRoot.toAbsolutePath().normalize();
            while (cursor != null) {
                addAutomaticWorkshopCandidates(candidates, cursor);
                cursor = cursor.getParent();
            }
        }
        if (configuredWorkshopDirs != null) {
            for (Path configured : configuredWorkshopDirs) {
                if (configured != null) {
                    addConfiguredWorkshopCandidates(candidates, configured.toAbsolutePath().normalize());
                }
            }
        }
        return candidates.stream().filter(Files::isDirectory).toList();
    }

    private static void addAutomaticWorkshopCandidates(Set<Path> candidates, Path base) {
        candidates.add(base.resolve("workshop").resolve("content").resolve("108600"));
        candidates.add(base.resolve("steamapps").resolve("workshop").resolve("content").resolve("108600"));
    }

    private static void addConfiguredWorkshopCandidates(Set<Path> candidates, Path base) {
        candidates.add(base);
        candidates.add(base.resolve("108600"));
        candidates.add(base.resolve("content").resolve("108600"));
        candidates.add(base.resolve("workshop").resolve("content").resolve("108600"));
        candidates.add(base.resolve("steamapps").resolve("workshop").resolve("content").resolve("108600"));
    }

    private void scanModJavaDir(Path javaDir, String source, Map<String, DiscoveredPlugin> byId,
                                Set<String> duplicateIds) {
        if (!Files.isDirectory(javaDir)) {
            return;
        }
        scanJarDirectory(javaDir, source, false, byId, duplicateIds);
    }

    private void scanJarDirectory(Path dir, String source, boolean alwaysEnabled,
                                  Map<String, DiscoveredPlugin> byId, Set<String> duplicateIds) {
        try (Stream<Path> stream = Files.list(dir)) {
            stream.filter(p -> Files.isRegularFile(p) && p.getFileName().toString().toLowerCase().endsWith(".jar"))
                    .sorted()
                    .forEach(jar -> tryLoad(jar, source, alwaysEnabled, byId, duplicateIds));
        } catch (IOException e) {
            logger.error("Failed to list plugin directory " + dir, e);
            recordRefusal(dir.resolve("_unreadable_.jar"), "", alwaysEnabled, null,
                    "Cannot enumerate Java plugin directory: " + e.getMessage());
        }
    }

    private void tryLoad(Path jar, String source, boolean alwaysEnabled,
                         Map<String, DiscoveredPlugin> byId, Set<String> duplicateIds) {
        String pluginId = "";
        PluginEnvironment pluginEnvironment = null;
        try {
            PluginManifest manifest = parser.parseJar(jar);
            pluginId = manifest.getId();
            pluginEnvironment = manifest.getEnvironment();
            List<String> protectedHits = packageScanner.findProtectedPackages(jar);
            if (!protectedHits.isEmpty()) {
                logger.error("Rejecting plugin " + jar + ": bundles protected packages " + protectedHits);
                recordRefusal(jar, pluginId, alwaysEnabled, pluginEnvironment, "Bundles protected packages " + protectedHits);
                return;
            }
            String hash = HashUtil.sha256(jar);
            DiscoveredPlugin discovered = new DiscoveredPlugin(jar, manifest, hash, source, alwaysEnabled);
            if (duplicateIds.contains(manifest.getId())) {
                logger.error("Rejecting additional plugin with duplicate id '" + manifest.getId() + "': " + jar);
                recordRefusal(discovered, "Conflicting duplicate Java plugin ID " + manifest.getId());
                return;
            }
            DiscoveredPlugin existing = byId.get(manifest.getId());
            if (existing != null) {
                if (!alwaysEnabled && !existing.isAlwaysEnabled() && existing.getSha256().equals(hash)) {
                    existing.addEquivalentJarPath(jar);
                    logger.warn("Coalescing byte-identical plugin id '" + manifest.getId() + "' from "
                            + existing.getJarPath() + " and " + jar);
                    return;
                }
                logger.error("Duplicate plugin id '" + manifest.getId() + "': "
                        + existing.getJarPath() + " and " + jar + " — rejecting every copy");
                String reason = "Conflicting duplicate Java plugin ID " + manifest.getId();
                recordRefusal(existing, reason);
                recordRefusal(discovered, reason);
                byId.remove(manifest.getId());
                duplicateIds.add(manifest.getId());
                return;
            }
            byId.put(manifest.getId(), discovered);
            logger.info("Discovered plugin " + manifest.getId() + " v" + manifest.getVersion()
                    + " from " + source + " (" + jar.getFileName() + ", sha256=" + hash.substring(0, 12) + "...)");
            logger.warn("Plugin " + manifest.getId()
                    + " is trusted executable code; runtime discovery cannot prove its publisher signature");
        } catch (ManifestValidationException e) {
            logger.error("Invalid plugin manifest in " + jar + ": " + e.getMessage(), e);
            recordRefusal(jar, pluginId, alwaysEnabled, pluginEnvironment, "Invalid plugin manifest: " + e.getMessage());
        } catch (IOException e) {
            logger.error("Failed to read plugin JAR " + jar, e);
            recordRefusal(jar, pluginId, alwaysEnabled, pluginEnvironment, "Cannot read Java plugin: " + e.getMessage());
        } catch (RuntimeException e) {
            logger.error("Unexpected error discovering plugin " + jar, e);
            recordRefusal(jar, pluginId, alwaysEnabled, pluginEnvironment, "Java discovery failed: " + e.getMessage());
        }
    }

    private void recordRefusal(DiscoveredPlugin plugin, String reason) {
        Set<String> owners = plugin.isZombieBuddy() ? Set.of(plugin.getZombieBuddyMetadata().modId())
                : readRefusalOwners(plugin.getEquivalentJarPaths());
        refusals.add(new DiscoveryRefusal(plugin.getJarPath(), owners, plugin.getId(), plugin.isAlwaysEnabled(),
                plugin.getManifest().getEnvironment(), reason, plugin.isZombieBuddy()));
    }

    private void recordRefusal(Path jar, String pluginId, boolean alwaysEnabled, PluginEnvironment environment, String reason) {
        refusals.add(new DiscoveryRefusal(jar, readRefusalOwners(Set.of(jar)), pluginId, alwaysEnabled, environment, reason));
    }

    private Set<String> readRefusalOwners(Set<Path> jarPaths) {
        try {
            return EnabledModResolver.resolveOwningModIds(jarPaths);
        } catch (RuntimeException failedMetadata) {
            logger.error("Cannot identify rejected Java plugin owner", failedMetadata);
            // Preserve folder identity when an unreadable mod.info prevents resolving its declared ID.
            Set<String> fallback = new LinkedHashSet<>();
            for (Path jar : jarPaths) {
                Path cursor = jar.getParent();
                for (int depth = 0; cursor != null && depth < 6; depth++, cursor = cursor.getParent()) {
                    if (cursor.getFileName() != null && (cursor.getFileName().toString().equals("common")
                            || cursor.getFileName().toString().matches("42(?:\\.\\d+)*"))) {
                        if (cursor.getParent() != null) fallback.add(cursor.getParent().getFileName().toString());
                        break;
                    }
                }
            }
            return fallback;
        }
    }

    private static boolean isBackupLikeModDirectory(Path modDir) {
        String name = modDir.getFileName().toString().toLowerCase();
        return name.contains(".fjl-backup-")
                || name.contains(".backup-")
                || name.contains(".bak-")
                || name.endsWith(".backup")
                || name.endsWith(".bak");
    }
}
