package com.fadedmods.fjl.api;

import java.util.Collections;
import java.util.List;
import java.util.Map;
import java.util.Objects;

/**
 * Parsed META-INF/faded-java-mod.json content.
 */
public final class PluginManifest {

    public static final String MANIFEST_RESOURCE = "META-INF/faded-java-mod.json";
    public static final int CURRENT_SCHEMA = 1;

    private final int schemaVersion;
    private final String id;
    private final String name;
    private final FJLVersion version;
    private final String description;
    private final List<String> authors;
    private final PluginEnvironment environment;
    private final FJLVersion minimumLoaderVersion;
    private final List<String> supportedPZBuilds;
    private final Map<String, List<String>> entrypoints;
    private final Map<String, List<String>> mixinConfigs;
    private final Map<String, String> depends;
    private final Map<String, String> optionalDepends;
    private final List<String> conflicts;
    private final boolean transforming;
    private final boolean required;

    public PluginManifest(
            int schemaVersion,
            String id,
            String name,
            FJLVersion version,
            String description,
            List<String> authors,
            PluginEnvironment environment,
            FJLVersion minimumLoaderVersion,
            List<String> supportedPZBuilds,
            Map<String, List<String>> entrypoints,
            Map<String, List<String>> mixinConfigs,
            Map<String, String> depends,
            Map<String, String> optionalDepends,
            List<String> conflicts,
            boolean transforming,
            boolean required
    ) {
        this.schemaVersion = schemaVersion;
        this.id = Objects.requireNonNull(id, "id");
        this.name = name == null ? id : name;
        this.version = Objects.requireNonNull(version, "version");
        this.description = description == null ? "" : description;
        this.authors = authors == null ? List.of() : List.copyOf(authors);
        this.environment = Objects.requireNonNull(environment, "environment");
        this.minimumLoaderVersion = Objects.requireNonNull(minimumLoaderVersion, "minimumLoaderVersion");
        this.supportedPZBuilds = supportedPZBuilds == null ? List.of() : List.copyOf(supportedPZBuilds);
        this.entrypoints = entrypoints == null ? Map.of() : copyListMap(entrypoints);
        this.mixinConfigs = mixinConfigs == null ? Map.of() : copyListMap(mixinConfigs);
        this.depends = depends == null ? Map.of() : Map.copyOf(depends);
        this.optionalDepends = optionalDepends == null ? Map.of() : Map.copyOf(optionalDepends);
        this.conflicts = conflicts == null ? List.of() : List.copyOf(conflicts);
        this.transforming = transforming;
        this.required = required;
    }

    public int getSchemaVersion() {
        return schemaVersion;
    }

    public String getId() {
        return id;
    }

    public String getName() {
        return name;
    }

    public FJLVersion getVersion() {
        return version;
    }

    public String getDescription() {
        return description;
    }

    public List<String> getAuthors() {
        return authors;
    }

    public PluginEnvironment getEnvironment() {
        return environment;
    }

    public FJLVersion getMinimumLoaderVersion() {
        return minimumLoaderVersion;
    }

    public List<String> getSupportedPZBuilds() {
        return supportedPZBuilds;
    }

    public Map<String, List<String>> getEntrypoints() {
        return entrypoints;
    }

    public List<String> getEntrypoints(String side) {
        return entrypoints.getOrDefault(side, List.of());
    }

    public Map<String, List<String>> getMixinConfigs() {
        return mixinConfigs;
    }

    public List<String> getMixinConfigs(String side) {
        return mixinConfigs.getOrDefault(side, List.of());
    }

    public Map<String, String> getDepends() {
        return depends;
    }

    public Map<String, String> getOptionalDepends() {
        return optionalDepends;
    }

    public List<String> getConflicts() {
        return conflicts;
    }

    public boolean isTransforming() {
        return transforming;
    }

    public boolean isRequired() {
        return required;
    }

    public boolean supportsBuild(FJLGameBuild build) {
        if (supportedPZBuilds.isEmpty()) {
            return true;
        }
        for (String pattern : supportedPZBuilds) {
            if (build.matches(pattern)) {
                return true;
            }
        }
        return false;
    }

    private static Map<String, List<String>> copyListMap(Map<String, List<String>> source) {
        Map<String, List<String>> out = new java.util.LinkedHashMap<>();
        for (Map.Entry<String, List<String>> e : source.entrySet()) {
            out.put(e.getKey(), e.getValue() == null ? List.of() : List.copyOf(e.getValue()));
        }
        return Collections.unmodifiableMap(out);
    }
}
