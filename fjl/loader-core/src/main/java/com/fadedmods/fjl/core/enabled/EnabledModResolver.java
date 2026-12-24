package com.fadedmods.fjl.core.enabled;

import com.fadedmods.fjl.api.FJLEnvironment;
import com.fadedmods.fjl.api.FJLLogger;
import com.fadedmods.fjl.core.discovery.DiscoveredPlugin;
import com.fadedmods.fjl.core.discovery.DiscoveryRefusal;
import com.google.gson.*;

import java.io.IOException;
import java.nio.charset.StandardCharsets;
import java.nio.file.*;
import java.util.*;
import java.util.function.Supplier;
import java.util.regex.Pattern;

/** Selects Java from exactly one game mod list, with explicit developer overrides. */
public final class EnabledModResolver {
    private static final Pattern MOD_LINE = Pattern.compile(
            "(?:^|[\\r\\n])\\s*mod\\s*=\\s*([^,\\r\\n}]+)", Pattern.CASE_INSENSITIVE);
    private static final Pattern MOD_INFO_ID = Pattern.compile("(?m)^\\s*id\\s*=\\s*(.+?)\\s*$");
    public record Decision(boolean enabled, String source) {}

    private final FJLLogger logger;
    private final Path profilesDir;
    private final Path zomboidHome;
    private final String profileName;
    private final String serverName;
    private final FJLEnvironment environment;
    private final Supplier<ModIdAliases> modIdAliases;
    private Set<String> startupMods;
    private ModSelectionRequest.Request startupRequest;

    public EnabledModResolver(FJLLogger logger, Path profilesDir, Path zomboidHome,
                              String profileName, String serverName, FJLEnvironment environment) {
        this(logger, profilesDir, zomboidHome, profileName, serverName, environment, () -> ModIdAliases.EMPTY);
    }

    public EnabledModResolver(FJLLogger logger, Path profilesDir, Path zomboidHome,
                              String profileName, String serverName, FJLEnvironment environment,
                              Supplier<ModIdAliases> modIdAliases) {
        this.logger = logger;
        this.profilesDir = profilesDir;
        this.zomboidHome = zomboidHome;
        this.profileName = profileName == null ? "default" : profileName;
        if (!this.profileName.matches("[a-zA-Z0-9_.-]+") || this.profileName.equals("..")) {
            throw new IllegalArgumentException("Invalid FJL profile name");
        }
        this.serverName = serverName;
        this.environment = environment;
        this.modIdAliases = modIdAliases;
    }

    public Map<String, Decision> resolve(List<DiscoveredPlugin> discovered) {
        if (startupMods == null) {
            startupRequest = environment == FJLEnvironment.CLIENT
                    ? ModSelectionRequest.consume(zomboidHome, profileName, logger) : null;
            if (startupRequest != null) {
                startupRequest = new ModSelectionRequest.Request(canonicalModIds(startupRequest.modIds()),
                        startupRequest.target());
            }
            startupMods = startupRequest == null ? readPzEnabledMods() : startupRequest.modIds();
            if (startupRequest != null) logger.info("Using one-shot Java selection for " + startupRequest.target());
        }
        return resolveForMods(discovered, startupMods, true);
    }

    public ModSelectionRequest.Request getStartupRequest() { return startupRequest; }
    public String getProfileName() { return profileName; }

    Set<String> canonicalModIds(Set<String> modIds) {
        ModIdAliases aliases = modIdAliases.get();
        Set<String> canonical = new LinkedHashSet<>();
        modIds.forEach(id -> canonical.add(aliases.resolve(id)));
        return Collections.unmodifiableSet(canonical);
    }

    public Map<String, Decision> resolveForMods(List<DiscoveredPlugin> discovered, Set<String> modIds) {
        return resolveForMods(discovered, modIds, false);
    }

    private Map<String, Decision> resolveForMods(List<DiscoveredPlugin> discovered, Set<String> modIds, boolean log) {
        ProfileData profile = loadProfile();
        ModIdAliases aliases = modIdAliases.get();
        Set<String> normalized = normalizeSelection(modIds, aliases);
        Map<String, Integer> legacyOwners = new HashMap<>();
        Set<String> canonicalIds = new HashSet<>();
        for (DiscoveredPlugin plugin : discovered) {
            canonicalIds.add(plugin.getId());
            if (plugin.isZombieBuddy()) legacyOwners.merge(plugin.getZombieBuddyMetadata().legacyPluginId(), 1, Integer::sum);
        }
        Map<String, Decision> decisions = new LinkedHashMap<>();
        for (DiscoveredPlugin plugin : discovered) {
            String id = plugin.getId();
            String legacyId = plugin.isZombieBuddy() ? plugin.getZombieBuddyMetadata().legacyPluginId() : null;
            boolean aliasAvailable = legacyId != null && (legacyId.equals(id) || !canonicalIds.contains(legacyId));
            boolean legacyDisabled = aliasAvailable && profile.disable.contains(legacyId);
            boolean legacyEnabled = aliasAvailable && !profile.source.equals("modList") && profile.enable.contains(legacyId);
            Decision decision;
            if (profile.disable.contains(id)) {
                decision = new Decision(false, "disabled via profile override");
            } else if (legacyDisabled) {
                // A previous explicit disable must keep every possible owner disabled.
                decision = new Decision(false, "disabled via legacy profile override " + legacyId);
            } else if (!profile.source.equals("modList") && profile.enable.contains(id)) {
                decision = new Decision(true, "enabled via profile override");
            } else if (legacyEnabled && legacyOwners.getOrDefault(legacyId, 0) == 1) {
                decision = new Decision(true, "enabled via legacy profile alias " + legacyId);
            } else if (legacyEnabled) {
                decision = new Decision(false, "ambiguous legacy profile alias " + legacyId
                        + "; choose the owning mod ID or owner-specific plugin ID");
            } else if (plugin.isAlwaysEnabled()) {
                decision = new Decision(true, "enabled via standalone folder");
            } else if (!profile.source.equals("modList") && profile.loadAll) {
                decision = new Decision(true, "enabled via profile loadAllDiscovered");
            } else {
                String match = profile.source.equals("profile") ? null : resolveOwningModIds(plugin, aliases).stream()
                        .filter(mod -> normalized.contains(normalizeModId(mod))).sorted().findFirst().orElse(null);
                decision = match == null ? new Decision(false, "disabled: mod not enabled")
                        : new Decision(true, "enabled via mod list (" + match + ")");
            }
            decisions.put(id, decision);
            if (log) logger.info("Plugin " + id + " " + decision.source());
        }
        return decisions;
    }

    private ProfileData loadProfile() {
        Path file = profilesDir.resolve(profileName + ".json");
        ProfileData data = new ProfileData();
        if (!Files.isRegularFile(file)) return data;
        try {
            JsonObject object = JsonParser.parseString(Files.readString(file, StandardCharsets.UTF_8)).getAsJsonObject();
            if (!object.has("pluginSource")) object = migrateLegacyProfile(file, object);
            data.source = object.get("pluginSource").getAsString();
            if (!Set.of("modList", "profile", "both").contains(data.source)) {
                throw new IllegalArgumentException("Unknown pluginSource " + data.source);
            }
            data.loadAll = object.has("loadAllDiscovered") && object.get("loadAllDiscovered").getAsBoolean();
            readIds(object, "enabledPlugins", data.enable);
            readIds(object, "disabledPlugins", data.disable);
            return data;
        } catch (Exception failure) {
            // A malformed override must not quietly discard a user's explicit disable.
            throw new IllegalStateException("Cannot safely read FJL profile " + file, failure);
        }
    }

    private JsonObject migrateLegacyProfile(Path file, JsonObject object) throws IOException {
        // Legacy lists were installer inventory, not evidence that the owning mod is active.
        Path backup = file.resolveSibling(file.getFileName() + ".pre-mod-list.bak");
        if (!Files.exists(backup)) Files.copy(file, backup);
        JsonObject migrated = object.deepCopy();
        migrated.addProperty("schemaVersion", 2);
        migrated.addProperty("pluginSource", "modList");
        migrated.add("legacyEnabledPlugins", object.has("enabledPlugins")
                ? object.get("enabledPlugins").deepCopy() : new JsonArray());
        migrated.addProperty("legacyLoadAllDiscovered", object.has("loadAllDiscovered")
                && object.get("loadAllDiscovered").getAsBoolean());
        migrated.add("enabledPlugins", new JsonArray());
        migrated.addProperty("loadAllDiscovered", false);
        atomicWrite(file, new GsonBuilder().setPrettyPrinting().create().toJson(migrated));
        logger.info("Migrated profile " + profileName + " to modList; old inventory backed up at " + backup);
        return migrated;
    }

    private static void readIds(JsonObject object, String field, Set<String> target) {
        if (!object.has(field)) return;
        for (JsonElement value : object.getAsJsonArray(field)) target.add(value.getAsString());
    }

    /** Never merge a menu list, server list, latest save, or arbitrary historical saves. */
    public Set<String> readPzEnabledMods() {
        try {
            if (environment == FJLEnvironment.SERVER) {
                String name = serverName == null ? "servertest" : serverName;
                if (!name.matches("[a-zA-Z0-9_. -]+") || name.equals("..")) {
                    throw new IllegalArgumentException("Invalid server name");
                }
                Path ini = zomboidHome.resolve("Server").resolve(name + ".ini");
                Set<String> ids = new LinkedHashSet<>();
                if (Files.isRegularFile(ini)) {
                    for (String line : Files.readAllLines(ini, StandardCharsets.UTF_8)) {
                        if (line.stripLeading().startsWith("Mods=")) {
                            String value = line.stripLeading().substring(5);
                            for (String id : value.split(";")) if (!id.isBlank()) ids.add(normalizeModId(id));
                        }
                    }
                }
                return Set.copyOf(ids);
            }
            Path defaults = zomboidHome.resolve("mods/default.txt");
            return Files.isRegularFile(defaults) ? parseModsTxt(defaults) : Set.of();
        } catch (IOException failure) {
            throw new IllegalStateException("Cannot read authoritative game mod list", failure);
        }
    }

    public static Set<String> parseModsTxt(Path file) throws IOException {
        Set<String> ids = new LinkedHashSet<>();
        var matcher = MOD_LINE.matcher(Files.readString(file, StandardCharsets.UTF_8));
        while (matcher.find()) {
            String id = normalizeModId(matcher.group(1));
            if (!id.isEmpty()) ids.add(id);
        }
        return Set.copyOf(ids);
    }

    public Set<String> resolveOwningModIds(DiscoveredPlugin plugin) {
        return resolveOwningModIds(plugin, modIdAliases.get());
    }

    private static Set<String> resolveOwningModIds(DiscoveredPlugin plugin, ModIdAliases aliases) {
        Set<String> ids = new LinkedHashSet<>();
        for (Path jar : plugin.getEquivalentJarPaths()) {
            String owner = aliases.ownerOf(jar);
            if (owner != null) ids.add(owner);
            else if (plugin.isZombieBuddy()) ids.add(plugin.getZombieBuddyMetadata().modId());
            else ids.addAll(resolveOwningModIds(List.of(jar)));
        }
        return Set.copyOf(ids);
    }

    public static Set<String> resolveOwningModIds(Collection<Path> jarPaths) {
        Set<String> ids = new LinkedHashSet<>();
        for (Path jar : jarPaths) {
            // Support both FJL {42,common}/java and ZombieBuddy {42,common}/media/java.
            Path cursor = jar.getParent();
            for (int depth = 0; cursor != null && depth < 6; depth++, cursor = cursor.getParent()) {
                if (cursor.getFileName() == null) break;
                String name = cursor.getFileName().toString();
                if (!(name.equals("common") || name.matches("42(?:\\.\\d+)*"))) continue;
                Path modRoot = cursor.getParent();
                if (modRoot == null) break;
                boolean declared = false;
                for (Path info : List.of(cursor.resolve("mod.info"), modRoot.resolve("mod.info"),
                        modRoot.resolve("common/mod.info"), modRoot.resolve("42/mod.info"))) {
                    if (!Files.isRegularFile(info)) continue;
                    try {
                        var matcher = MOD_INFO_ID.matcher(Files.readString(info, StandardCharsets.UTF_8));
                        if (matcher.find()) {
                            ids.add(displayModId(matcher.group(1)));
                            declared = true;
                            break;
                        }
                    } catch (IOException failure) {
                        throw new IllegalStateException("Cannot read owning mod " + info, failure);
                    }
                }
                // Folder names are only a fallback when no declared mod ID exists.
                if (!declared) ids.add(modRoot.getFileName().toString());
                break;
            }
        }
        ids.remove("");
        return Set.copyOf(ids);
    }

    /** Apply exactly the same selection policy to candidates rejected before a container exists. */
    public boolean isRefusalSelected(DiscoveryRefusal refusal, Set<String> modIds) {
        ProfileData profile = loadProfile();
        if (profile.disable.contains(refusal.pluginId())) return false;
        String legacyId = null;
        if (refusal.zombieBuddy() && refusal.pluginId().matches("zb\\..+\\.owner\\.[0-9a-f]{16}")) {
            legacyId = refusal.pluginId().substring(0, refusal.pluginId().lastIndexOf(".owner."));
        }
        if (legacyId != null && profile.disable.contains(legacyId)) return false;
        if (!profile.source.equals("modList") && profile.enable.contains(refusal.pluginId())) return true;
        // A legacy enable must surface a broken candidate, never quietly discard its refusal.
        if (legacyId != null && !profile.source.equals("modList") && profile.enable.contains(legacyId)) return true;
        if (refusal.alwaysEnabled()) return true;
        if (!profile.source.equals("modList") && profile.loadAll) return true;
        if (profile.source.equals("profile")) return false;
        ModIdAliases aliases = modIdAliases.get();
        Set<String> normalized = normalizeSelection(modIds, aliases);
        String effectiveOwner = aliases.ownerOf(refusal.path());
        if (effectiveOwner != null) {
            if (normalized.contains(normalizeModId(effectiveOwner))) return true;
            if (refusal.ownerModIds().size() <= 1) return false;
        }
        return refusal.ownerModIds().stream().map(EnabledModResolver::normalizeModId).anyMatch(normalized::contains);
    }

    private static Set<String> normalizeSelection(Set<String> modIds, ModIdAliases aliases) {
        Set<String> normalized = new HashSet<>();
        modIds.forEach(id -> normalized.add(normalizeModId(aliases.resolve(id))));
        return normalized;
    }

    private static String displayModId(String raw) {
        String id = raw.trim();
        if (id.length() >= 2 && ((id.startsWith("\"") && id.endsWith("\""))
                || (id.startsWith("'") && id.endsWith("'")))) id = id.substring(1, id.length() - 1).trim();
        while (id.startsWith("\\")) id = id.substring(1).trim();
        return id;
    }

    public static String normalizeModId(String raw) {
        return raw == null ? "" : displayModId(raw).toLowerCase(Locale.ROOT);
    }

    static void atomicWrite(Path file, String text) throws IOException {
        Files.createDirectories(file.getParent());
        Path temporary = Files.createTempFile(file.getParent(), "fjl-selection-", ".tmp");
        try {
            Files.writeString(temporary, text, StandardCharsets.UTF_8);
            try { Files.move(temporary, file, StandardCopyOption.REPLACE_EXISTING, StandardCopyOption.ATOMIC_MOVE); }
            catch (AtomicMoveNotSupportedException ignored) { Files.move(temporary, file, StandardCopyOption.REPLACE_EXISTING); }
        } finally { Files.deleteIfExists(temporary); }
    }

    private static final class ProfileData {
        final Set<String> enable = new HashSet<>();
        final Set<String> disable = new HashSet<>();
        String source = "modList";
        boolean loadAll;
    }

    public static void writeDefaultProfile(Path profilesDir, List<String> enabledPluginIds) throws IOException {
        JsonObject object = new JsonObject();
        object.addProperty("schemaVersion", 2);
        object.addProperty("pluginSource", "modList");
        object.addProperty("loadAllDiscovered", false);
        object.addProperty("fallbackLoadNonTransforming", false);
        // Preserve installer inventory without forcing inactive hybrid mods on.
        object.add("legacyEnabledPlugins", new Gson().toJsonTree(enabledPluginIds));
        object.add("enabledPlugins", new JsonArray());
        object.add("disabledPlugins", new JsonArray());
        atomicWrite(profilesDir.resolve("default.json"), new GsonBuilder().setPrettyPrinting().create().toJson(object));
    }
}
