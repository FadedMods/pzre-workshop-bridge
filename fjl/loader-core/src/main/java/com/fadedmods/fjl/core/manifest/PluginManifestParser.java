package com.fadedmods.fjl.core.manifest;

import com.fadedmods.fjl.api.FJLVersion;
import com.fadedmods.fjl.api.LoaderConstants;
import com.fadedmods.fjl.api.PluginEnvironment;
import com.fadedmods.fjl.api.PluginManifest;
import com.fadedmods.fjl.api.VersionConstraint;
import com.fadedmods.fjl.core.util.PluginIdValidator;
import com.google.gson.Gson;
import com.google.gson.GsonBuilder;
import com.google.gson.JsonArray;
import com.google.gson.JsonElement;
import com.google.gson.JsonObject;
import com.google.gson.JsonParser;
import com.google.gson.JsonSyntaxException;

import java.io.IOException;
import java.io.InputStream;
import java.io.InputStreamReader;
import java.nio.charset.StandardCharsets;
import java.nio.file.Path;
import java.util.ArrayList;
import java.util.LinkedHashMap;
import java.util.List;
import java.util.Map;
import java.util.jar.JarEntry;
import java.util.jar.JarFile;

/**
 * Parses and validates META-INF/faded-java-mod.json.
 */
public final class PluginManifestParser {

    private static final Gson GSON = new GsonBuilder().create();

    public PluginManifest parseJar(Path jarPath) throws IOException {
        try (JarFile jar = new JarFile(jarPath.toFile())) {
            JarEntry entry = jar.getJarEntry(PluginManifest.MANIFEST_RESOURCE);
            if (entry == null) {
                throw new ManifestValidationException(
                        "Missing " + PluginManifest.MANIFEST_RESOURCE + " in " + jarPath);
            }
            try (InputStream in = jar.getInputStream(entry)) {
                return parse(in);
            }
        }
    }

    public PluginManifest parse(InputStream in) throws IOException {
        try (InputStreamReader reader = new InputStreamReader(in, StandardCharsets.UTF_8)) {
            JsonElement rootEl = JsonParser.parseReader(reader);
            if (!rootEl.isJsonObject()) {
                throw new ManifestValidationException("Manifest root must be a JSON object");
            }
            return parseObject(rootEl.getAsJsonObject());
        } catch (JsonSyntaxException e) {
            throw new ManifestValidationException("Invalid JSON in plugin manifest", e);
        }
    }

    public PluginManifest parseJson(String json) {
        try {
            JsonElement rootEl = JsonParser.parseString(json);
            if (!rootEl.isJsonObject()) {
                throw new ManifestValidationException("Manifest root must be a JSON object");
            }
            return parseObject(rootEl.getAsJsonObject());
        } catch (JsonSyntaxException e) {
            throw new ManifestValidationException("Invalid JSON in plugin manifest", e);
        }
    }

    private PluginManifest parseObject(JsonObject o) {
        int schema = requireInt(o, "schemaVersion");
        if (schema != PluginManifest.CURRENT_SCHEMA) {
            throw new ManifestValidationException(
                    "Unsupported schemaVersion " + schema + " (expected " + PluginManifest.CURRENT_SCHEMA + ")");
        }

        String id = requireString(o, "id");
        PluginIdValidator.requireValid(id);

        String name = optionalString(o, "name", id);
        FJLVersion version = FJLVersion.parse(requireString(o, "version"));
        String description = optionalString(o, "description", "");
        List<String> authors = optionalStringList(o, "authors");
        PluginEnvironment environment = PluginEnvironment.parse(requireString(o, "environment"));
        FJLVersion minLoader = FJLVersion.parse(requireString(o, "minimumLoaderVersion"));
        List<String> builds = optionalStringList(o, "supportedPZBuilds");
        for (String buildPattern : builds) {
            if (!buildPattern.matches("(?:[0-9]+|\\*)(?:\\.(?:[0-9]+|\\*)){0,2}")) {
                throw new ManifestValidationException("Invalid supportedPZBuilds pattern: " + buildPattern);
            }
        }

        Map<String, List<String>> entrypoints = parseSideMap(o, "entrypoints");
        Map<String, List<String>> mixins = parseSideMap(o, "mixinConfigs");
        Map<String, String> depends = optionalStringMap(o, "depends");
        Map<String, String> optionalDepends = optionalStringMap(o, "optionalDepends");
        List<String> conflicts = optionalStringList(o, "conflicts");
        boolean transforming = o.has("transforming") && o.get("transforming").getAsBoolean();
        boolean required = !o.has("required") || o.get("required").getAsBoolean();

        validateSideDeclarations(environment, entrypoints, "entrypoints", true);
        validateSideDeclarations(environment, mixins, "mixinConfigs", false);
        validateClassNames(entrypoints, "entrypoints");
        validateResourceNames(mixins);
        validateDependencyMap(depends, "depends");
        validateDependencyMap(optionalDepends, "optionalDepends");
        for (String conflict : conflicts) {
            PluginIdValidator.requireValid(conflict);
        }
        boolean hasMixins = mixins.values().stream().anyMatch(list -> !list.isEmpty());
        if (hasMixins && !transforming) {
            throw new ManifestValidationException("mixinConfigs require transforming=true");
        }
        if (transforming && !hasMixins) {
            throw new ManifestValidationException("transforming=true requires at least one Mixin config");
        }

        // Ensure fjl dependency when not present
        if (!depends.containsKey(LoaderConstants.FJL_DEPENDENCY_ID)) {
            Map<String, String> withFjl = new LinkedHashMap<>(depends);
            withFjl.put(LoaderConstants.FJL_DEPENDENCY_ID, ">=" + minLoader.getRaw());
            depends = withFjl;
        }

        return new PluginManifest(
                schema,
                id,
                name,
                version,
                description,
                authors,
                environment,
                minLoader,
                builds,
                entrypoints,
                mixins,
                depends,
                optionalDepends,
                conflicts,
                transforming,
                required
        );
    }

    private static Map<String, List<String>> parseSideMap(JsonObject o, String field) {
        Map<String, List<String>> map = new LinkedHashMap<>();
        map.put("common", List.of());
        map.put("client", List.of());
        map.put("server", List.of());
        if (!o.has(field) || o.get(field).isJsonNull()) {
            return map;
        }
        if (!o.get(field).isJsonObject()) {
            throw new ManifestValidationException(field + " must be an object");
        }
        JsonObject sides = o.getAsJsonObject(field);
        for (String key : sides.keySet()) {
            if (!List.of("common", "client", "server").contains(key)) {
                throw new ManifestValidationException(field + " contains unknown side: " + key);
            }
        }
        for (String side : List.of("common", "client", "server")) {
            if (sides.has(side)) {
                if (!sides.get(side).isJsonArray()) {
                    throw new ManifestValidationException(field + "." + side + " must be an array");
                }
                map.put(side, toStringList(sides.getAsJsonArray(side), field + "." + side));
            }
        }
        return map;
    }

    private static List<String> toStringList(JsonArray arr, String ctx) {
        List<String> list = new ArrayList<>();
        for (JsonElement el : arr) {
            if (!el.isJsonPrimitive() || !el.getAsJsonPrimitive().isString()) {
                throw new ManifestValidationException(ctx + " must contain only strings");
            }
            list.add(el.getAsString());
        }
        return list;
    }

    private static String requireString(JsonObject o, String field) {
        if (!o.has(field) || o.get(field).isJsonNull()) {
            throw new ManifestValidationException("Missing required field: " + field);
        }
        if (!o.get(field).isJsonPrimitive() || !o.get(field).getAsJsonPrimitive().isString()) {
            throw new ManifestValidationException(field + " must be a string");
        }
        String v = o.get(field).getAsString();
        if (v.isBlank()) {
            throw new ManifestValidationException(field + " must not be blank");
        }
        return v;
    }

    private static int requireInt(JsonObject o, String field) {
        if (!o.has(field) || o.get(field).isJsonNull()) {
            throw new ManifestValidationException("Missing required field: " + field);
        }
        try {
            return o.get(field).getAsInt();
        } catch (Exception e) {
            throw new ManifestValidationException(field + " must be an integer", e);
        }
    }

    private static String optionalString(JsonObject o, String field, String def) {
        if (!o.has(field) || o.get(field).isJsonNull()) {
            return def;
        }
        return o.get(field).getAsString();
    }

    private static List<String> optionalStringList(JsonObject o, String field) {
        if (!o.has(field) || o.get(field).isJsonNull()) {
            return List.of();
        }
        if (!o.get(field).isJsonArray()) {
            throw new ManifestValidationException(field + " must be an array");
        }
        return toStringList(o.getAsJsonArray(field), field);
    }

    private static Map<String, String> optionalStringMap(JsonObject o, String field) {
        Map<String, String> map = new LinkedHashMap<>();
        if (!o.has(field) || o.get(field).isJsonNull()) {
            return map;
        }
        if (!o.get(field).isJsonObject()) {
            throw new ManifestValidationException(field + " must be an object");
        }
        JsonObject obj = o.getAsJsonObject(field);
        for (Map.Entry<String, JsonElement> e : obj.entrySet()) {
            if (!e.getValue().isJsonPrimitive() || !e.getValue().getAsJsonPrimitive().isString()) {
                throw new ManifestValidationException(field + "." + e.getKey() + " must be a string");
            }
            map.put(e.getKey(), e.getValue().getAsString());
        }
        return map;
    }

    private static void validateSideDeclarations(
            PluginEnvironment environment,
            Map<String, List<String>> declarations,
            String field,
            boolean requireAny
    ) {
        if (environment == PluginEnvironment.CLIENT && !declarations.get("server").isEmpty()) {
            throw new ManifestValidationException("CLIENT plugin must not declare server " + field);
        }
        if (environment == PluginEnvironment.SERVER && !declarations.get("client").isEmpty()) {
            throw new ManifestValidationException("SERVER plugin must not declare client " + field);
        }
        if (requireAny && declarations.values().stream().allMatch(List::isEmpty)) {
            throw new ManifestValidationException("Plugin must declare at least one entrypoint");
        }
    }

    private static void validateClassNames(Map<String, List<String>> values, String field) {
        PatternHolder.validate(values, field, "[A-Za-z_$][A-Za-z0-9_$]*(?:\\.[A-Za-z_$][A-Za-z0-9_$]*)+");
    }

    private static void validateResourceNames(Map<String, List<String>> values) {
        PatternHolder.validate(values, "mixinConfigs", "(?!/)(?!.*\\.\\.)[^\\\\:]+\\.json");
    }

    private static void validateDependencyMap(Map<String, String> dependencies, String field) {
        for (Map.Entry<String, String> entry : dependencies.entrySet()) {
            if (!LoaderConstants.FJL_DEPENDENCY_ID.equals(entry.getKey())) {
                PluginIdValidator.requireValid(entry.getKey());
            }
            try {
                VersionConstraint.parse(entry.getValue());
            } catch (RuntimeException e) {
                throw new ManifestValidationException(
                        field + "." + entry.getKey() + " has invalid version constraint", e);
            }
        }
    }

    private static final class PatternHolder {
        private static void validate(Map<String, List<String>> values, String field, String regex) {
            for (Map.Entry<String, List<String>> side : values.entrySet()) {
                for (String value : side.getValue()) {
                    if (value == null || !value.matches(regex)) {
                        throw new ManifestValidationException(
                                field + "." + side.getKey() + " contains invalid value: " + value);
                    }
                }
            }
        }
    }
}
