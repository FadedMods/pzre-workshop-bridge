package com.fadedmods.fjl.core.multiplayer;

import com.fadedmods.fjl.api.PluginEnvironment;
import com.fadedmods.fjl.api.FJLVersion;
import com.fadedmods.fjl.core.plugin.PluginContainerImpl;
import com.fadedmods.fjl.core.util.PluginIdValidator;
import com.google.gson.Gson;
import com.google.gson.GsonBuilder;
import com.google.gson.JsonArray;
import com.google.gson.JsonObject;

import java.nio.charset.StandardCharsets;
import java.security.MessageDigest;
import java.util.ArrayList;
import java.util.Collection;
import java.util.Comparator;
import java.util.HexFormat;
import java.util.HashSet;
import java.util.List;
import java.util.Set;

/**
 * Server-required plugin manifest digest for multiplayer matching.
 */
public final class PluginManifestDigest {

    public record PluginEntry(
            String id,
            String version,
            String sha256,
            PluginEnvironment environment,
            boolean required,
            boolean transforming
    ) {
    }

    public record Mismatch(
            String pluginId,
            String reason,
            String serverValue,
            String clientValue
    ) {
    }

    private static final Gson GSON = new GsonBuilder().create();
    private static final int MAX_MANIFEST_BYTES = 64 * 1024;
    private static final int MAX_PLUGINS = 256;
    private static final String SHA256_PATTERN = "(?i)[0-9a-f]{64}";

    public static List<PluginEntry> fromPlugins(Collection<PluginContainerImpl> plugins) {
        List<PluginEntry> entries = new ArrayList<>();
        for (PluginContainerImpl p : plugins) {
            if (!p.isEnabled()) {
                continue;
            }
            entries.add(new PluginEntry(
                    p.getId(),
                    p.getVersion().getRaw(),
                    p.getSha256(),
                    p.getEnvironment(),
                    p.isRequired(),
                    p.isTransforming()
            ));
        }
        entries.sort(Comparator.comparing(PluginEntry::id));
        return entries;
    }

    public static String toJson(List<PluginEntry> entries) {
        List<PluginEntry> sorted = new ArrayList<>(entries);
        sorted.sort(Comparator.comparing(PluginEntry::id));
        JsonObject root = new JsonObject();
        root.addProperty("schemaVersion", 1);
        JsonArray arr = new JsonArray();
        for (PluginEntry e : sorted) {
            JsonObject o = new JsonObject();
            o.addProperty("id", e.id());
            o.addProperty("version", e.version());
            o.addProperty("sha256", e.sha256());
            o.addProperty("environment", e.environment().name());
            o.addProperty("required", e.required());
            o.addProperty("transforming", e.transforming());
            arr.add(o);
        }
        root.add("plugins", arr);
        return GSON.toJson(root);
    }

    /** Parse and validate an untrusted network manifest. */
    public static List<PluginEntry> parseJson(String json) {
        if (json == null || json.isBlank()) {
            throw new IllegalArgumentException("plugin manifest is empty");
        }
        if (json.getBytes(StandardCharsets.UTF_8).length > MAX_MANIFEST_BYTES) {
            throw new IllegalArgumentException("plugin manifest exceeds " + MAX_MANIFEST_BYTES + " bytes");
        }
        JsonObject root;
        try {
            root = com.google.gson.JsonParser.parseString(json).getAsJsonObject();
        } catch (RuntimeException e) {
            throw new IllegalArgumentException("plugin manifest is not a JSON object", e);
        }
        if (!root.has("schemaVersion") || root.get("schemaVersion").getAsInt() != 1) {
            throw new IllegalArgumentException("unsupported plugin manifest schemaVersion");
        }
        if (!root.has("plugins") || !root.get("plugins").isJsonArray()) {
            throw new IllegalArgumentException("plugin manifest is missing plugins array");
        }
        JsonArray plugins = root.getAsJsonArray("plugins");
        if (plugins.size() > MAX_PLUGINS) {
            throw new IllegalArgumentException("plugin manifest contains more than " + MAX_PLUGINS + " plugins");
        }
        List<PluginEntry> result = new ArrayList<>();
        Set<String> ids = new HashSet<>();
        for (int i = 0; i < plugins.size(); i++) {
            JsonObject plugin;
            try {
                plugin = plugins.get(i).getAsJsonObject();
            } catch (RuntimeException e) {
                throw new IllegalArgumentException("plugin manifest entry " + i + " is not an object", e);
            }
            String id = requiredString(plugin, "id", i);
            PluginIdValidator.requireValid(id);
            if (!ids.add(id)) {
                throw new IllegalArgumentException("duplicate plugin id in network manifest: " + id);
            }
            String version = requiredString(plugin, "version", i);
            FJLVersion.parse(version);
            String sha256 = requiredString(plugin, "sha256", i);
            if (!sha256.matches(SHA256_PATTERN)) {
                throw new IllegalArgumentException("invalid SHA-256 for plugin " + id);
            }
            PluginEnvironment environment;
            try {
                environment = PluginEnvironment.valueOf(requiredString(plugin, "environment", i));
            } catch (IllegalArgumentException e) {
                throw new IllegalArgumentException("invalid environment for plugin " + id, e);
            }
            if (!plugin.has("required") || !plugin.get("required").isJsonPrimitive()
                    || !plugin.get("required").getAsJsonPrimitive().isBoolean()) {
                throw new IllegalArgumentException("invalid required flag for plugin " + id);
            }
            if (!plugin.has("transforming") || !plugin.get("transforming").isJsonPrimitive()
                    || !plugin.get("transforming").getAsJsonPrimitive().isBoolean()) {
                throw new IllegalArgumentException("invalid transforming flag for plugin " + id);
            }
            result.add(new PluginEntry(
                    id,
                    version,
                    sha256.toLowerCase(java.util.Locale.ROOT),
                    environment,
                    plugin.get("required").getAsBoolean(),
                    plugin.get("transforming").getAsBoolean()
            ));
        }
        result.sort(Comparator.comparing(PluginEntry::id));
        return List.copyOf(result);
    }

    public static String digestSha256(List<PluginEntry> entries) {
        try {
            MessageDigest md = MessageDigest.getInstance("SHA-256");
            md.update(toJson(entries).getBytes(StandardCharsets.UTF_8));
            return HexFormat.of().formatHex(md.digest());
        } catch (Exception e) {
            throw new IllegalStateException(e);
        }
    }

    /**
     * Compare client manifest against server.
     * SERVER-only plugins need not exist on client.
     * CLIENT-only plugins need not exist on server unless disallowed.
     * BOTH required / transforming must match id, version, hash.
     */
    public static List<Mismatch> compare(List<PluginEntry> server, List<PluginEntry> client, boolean allowOptionalBothMismatch) {
        List<Mismatch> mismatches = new ArrayList<>();
        for (PluginEntry s : server) {
            if (s.environment() == PluginEnvironment.SERVER) {
                continue; // not required on client
            }
            if (s.environment() == PluginEnvironment.CLIENT) {
                continue; // server shouldn't require client-only
            }
            // BOTH
            PluginEntry c = find(client, s.id());
            if (c == null) {
                if (s.required() || s.transforming()) {
                    mismatches.add(new Mismatch(s.id(), "missing_on_client", s.version() + "/" + s.sha256(), null));
                } else if (!allowOptionalBothMismatch) {
                    mismatches.add(new Mismatch(s.id(), "optional_missing_on_client", s.version(), null));
                }
                continue;
            }
            if (c.environment() != PluginEnvironment.BOTH) {
                mismatches.add(new Mismatch(s.id(), "environment_mismatch",
                        s.environment().name(), c.environment().name()));
                continue;
            }
            if (!s.version().equals(c.version())) {
                mismatches.add(new Mismatch(s.id(), "version_mismatch", s.version(), c.version()));
            }
            if (!s.sha256().equalsIgnoreCase(c.sha256())) {
                mismatches.add(new Mismatch(s.id(), "hash_mismatch", s.sha256(), c.sha256()));
            }
        }
        for (PluginEntry c : client) {
            if (c.environment() != PluginEnvironment.BOTH) {
                continue;
            }
            if (find(server, c.id()) == null
                    && (c.required() || c.transforming() || !allowOptionalBothMismatch)) {
                String reason = c.required() || c.transforming()
                        ? "extra_disallowed_on_client" : "optional_extra_disallowed_on_client";
                mismatches.add(new Mismatch(c.id(), reason, null, c.version() + "/" + c.sha256()));
            }
        }
        return mismatches;
    }

    public static String formatKickMessage(List<Mismatch> mismatches) {
        StringBuilder sb = new StringBuilder("FJL plugin mismatch:\n");
        for (Mismatch m : mismatches) {
            sb.append(" - ").append(m.pluginId()).append(": ").append(m.reason());
            if (m.serverValue() != null) {
                sb.append(" server=").append(m.serverValue());
            }
            if (m.clientValue() != null) {
                sb.append(" client=").append(m.clientValue());
            }
            sb.append('\n');
        }
        return sb.toString().trim();
    }

    private static PluginEntry find(List<PluginEntry> list, String id) {
        for (PluginEntry e : list) {
            if (e.id().equals(id)) {
                return e;
            }
        }
        return null;
    }

    private static String requiredString(JsonObject object, String name, int index) {
        if (!object.has(name) || !object.get(name).isJsonPrimitive()
                || !object.get(name).getAsJsonPrimitive().isString()) {
            throw new IllegalArgumentException("plugin manifest entry " + index + " has invalid " + name);
        }
        String value = object.get(name).getAsString();
        if (value.isBlank() || value.length() > 512) {
            throw new IllegalArgumentException("plugin manifest entry " + index + " has invalid " + name);
        }
        return value;
    }
}
