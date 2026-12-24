package com.fadedmods.fjl.core.compat.zombiebuddy;

import com.fadedmods.fjl.api.FJLVersion;

import java.nio.file.Path;
import java.util.List;
import java.util.Locale;
import java.util.Map;

/** Workshop ownership and upstream metadata; this is not an FJL plugin entrypoint. */
public record ZombieBuddyMetadata(String modId, String packageName, Path modInfoPath,
                                  String versionMin, String versionMax, boolean preload,
                                  List<String> requiredModIds, List<String> loadAfterModIds,
                                  String gameVersionMin, String gameVersionMax,
                                  Map<String, String> originalProperties, List<String> diagnostics) {
    public static final String COMPAT_VERSION = "2.4.0";

    public ZombieBuddyMetadata {
        requiredModIds = List.copyOf(requiredModIds);
        loadAfterModIds = List.copyOf(loadAfterModIds);
        originalProperties = Map.copyOf(originalProperties);
        diagnostics = List.copyOf(diagnostics);
    }

    /** Retains the constructor used by existing integrations and test fixtures. */
    public ZombieBuddyMetadata(String modId, String packageName, Path modInfoPath,
                               String versionMin, String versionMax, boolean preload) {
        this(modId, packageName, modInfoPath, versionMin, versionMax, preload,
                List.of(), List.of(), null, null, Map.of(), List.of());
    }

    /** Previous identity, retained as a profile alias only when its owner is unambiguous. */
    public String legacyPluginId() {
        return "zb." + packageName.toLowerCase(Locale.ROOT).replace('$', '_');
    }

    public boolean supportsGameVersion(String gameVersion) {
        return gameVersionRefusal(gameVersion) == null;
    }

    /** A null result means the declared game bounds permit this exact build. */
    public String gameVersionRefusal(String gameVersion) {
        if (gameVersionMin == null && gameVersionMax == null) return null;
        if (gameVersion == null || gameVersion.equals("0.0.0") || !gameVersion.matches("[0-9]+(?:\\.[0-9]+){1,2}")) {
            return "Cannot verify game version bounds for " + modId + ": a complete game version is required";
        }
        try {
            FJLVersion current = gameVersion(gameVersion);
            if (gameVersionMin != null && current.compareTo(gameVersion(gameVersionMin)) < 0) {
                return modId + " requires game version >= " + gameVersionMin + "; detected " + gameVersion;
            }
            if (gameVersionMax != null && current.compareTo(gameVersion(gameVersionMax)) > 0) {
                return modId + " requires game version <= " + gameVersionMax + "; detected " + gameVersion;
            }
            return null;
        } catch (IllegalArgumentException invalid) {
            return "Invalid game version bounds for " + modId + ": " + invalid.getMessage();
        }
    }

    private static FJLVersion gameVersion(String value) {
        if (!value.matches("[0-9]+(?:\\.[0-9]+){0,2}")) {
            throw new IllegalArgumentException("expected a numeric build, found " + value);
        }
        String[] parts = value.split("\\.");
        return FJLVersion.parse(parts[0] + "." + (parts.length > 1 ? parts[1] : "0")
                + "." + (parts.length > 2 ? parts[2] : "0"));
    }
}
