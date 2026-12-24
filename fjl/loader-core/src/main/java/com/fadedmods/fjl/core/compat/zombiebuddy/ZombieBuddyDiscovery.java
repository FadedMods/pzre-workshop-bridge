package com.fadedmods.fjl.core.compat.zombiebuddy;

import com.fadedmods.fjl.api.FJLVersion;
import com.fadedmods.fjl.api.PluginEnvironment;
import com.fadedmods.fjl.api.PluginManifest;
import com.fadedmods.fjl.core.discovery.DiscoveredPlugin;
import com.fadedmods.fjl.core.scan.ProtectedPackageScanner;
import com.fadedmods.fjl.core.util.HashUtil;

import java.io.IOException;
import java.nio.charset.StandardCharsets;
import java.nio.file.Files;
import java.nio.file.Path;
import java.util.LinkedHashMap;
import java.util.ArrayList;
import java.util.LinkedHashSet;
import java.util.List;
import java.util.Locale;
import java.util.Map;
import java.util.jar.JarFile;

/** Reads the same Java metadata as upstream, without executing or enabling a mod. */
public final class ZombieBuddyDiscovery {
    private static final String MOVEMENT_FIX_SHA256 =
            "0704d48880c745612636808a9e40497c444518338b970bcafe833b5336b37f52";
    private ZombieBuddyDiscovery() {}

    public static DiscoveredPlugin discover(Path root, String source) throws IOException {
        return discover(root, source, "42");
    }

    public static DiscoveredPlugin discover(Path root, String source, String gameVersion) throws IOException {
        Path versionDirectory = selectVersionDirectory(root, gameVersion);
        List<Path> directories = List.of(versionDirectory, root.resolve("common"), root);
        Map<String, String> effective = new LinkedHashMap<>();
        // The versioned metadata overrides common metadata, which overrides root defaults.
        for (Path directory : directories.reversed()) effective.putAll(readInfo(directory.resolve("mod.info")));
        for (Path directory : directories) {
            Path info = directory.resolve("mod.info");
            String relative = readInfo(info).get("javajarfile");
            if (relative == null) continue;
            Map<String, String> values = effective;
            String pkg = values.get("javapkgname");
            if ("me.zed_0xff.zombie_buddy".equals(pkg)) return null;
            if (pkg == null || !pkg.matches("[A-Za-z_$][\\w$]*(\\.[A-Za-z_$][\\w$]*)*")) {
                throw new IOException("Invalid/missing javaPkgName in " + info);
            }
            String modId = values.get("id");
            if (modId == null) {
                for (Path fallback : directories) {
                    modId = readInfo(fallback.resolve("mod.info")).get("id");
                    if (modId != null) break;
                }
            }
            if (modId == null || modId.isBlank()) throw new IOException("Missing owning mod id: " + info);
            relative = relative.replace('\\', '/');
            Path relativePath = Path.of(relative);
            if (relativePath.isAbsolute() || relative.contains(":") || !relative.toLowerCase(Locale.ROOT).endsWith(".jar")) {
                throw new IOException("javaJarFile must be a relative JAR path: " + info);
            }
            Path jar = null;
            for (Path base : List.of(directory, versionDirectory, root.resolve("common"))) {
                Path candidate = base.resolve(relativePath).toAbsolutePath().normalize();
                if (!candidate.startsWith(root.toAbsolutePath().normalize())) {
                    throw new IOException("javaJarFile escapes the mod directory: " + info);
                }
                if (Files.isRegularFile(candidate)) {
                    if (!candidate.toRealPath().startsWith(root.toRealPath())) {
                        throw new IOException("javaJarFile symlink escapes the mod directory: " + info);
                    }
                    jar = candidate;
                    break;
                }
            }
            if (jar == null) throw new IOException("Declared Java JAR is missing: " + info + " -> " + relative);
            try (JarFile archive = new JarFile(jar.toFile())) {
                if (archive.getJarEntry(PluginManifest.MANIFEST_RESOURCE) != null) return null;
            }
            List<String> protectedHits = new ProtectedPackageScanner().findProtectedPackages(jar, true);
            if (!protectedHits.isEmpty()) throw new IOException("JAR bundles protected packages " + protectedHits);
            String hash = HashUtil.sha256(jar);
            ZombieBuddyMetadata metadata = metadataFor(modId, pkg, info, values, hash);
            String id = metadata.legacyPluginId() + ".owner."
                    + HashUtil.sha256(normalizeOwnerId(modId).getBytes(StandardCharsets.UTF_8)).substring(0, 16);
            FJLVersion version;
            try { version = FJLVersion.parse(values.getOrDefault("modversion", "0.0.0")); }
            catch (RuntimeException ignored) { version = FJLVersion.parse("0.0.0"); }
            PluginEnvironment side = relative.contains("media/java/client/") ? PluginEnvironment.CLIENT
                    : relative.contains("media/java/server/") ? PluginEnvironment.SERVER : PluginEnvironment.BOTH;
            PluginManifest manifest = new PluginManifest(1, id, values.getOrDefault("name", modId), version,
                    "ZombieBuddy-compatible Java mod", List.of(), side, FJLVersion.parse("0.4.0"),
                    List.of("42.*"), Map.of(), Map.of(), Map.of(), Map.of(), List.of(), true, false);
            return new DiscoveredPlugin(jar, manifest, hash, source, false, metadata);
        }
        return null;
    }

    static ZombieBuddyMetadata metadataFor(String modId, String pkg, Path info,
                                           Map<String, String> values, String hash) throws IOException {
        String required = values.get("require");
        List<String> diagnostics = new ArrayList<>();
        if (required != null && required.startsWith("require=")) {
            if ("PZ3D-PATCHES".equals(modId) && "com.max.pz3dfix".equals(pkg)
                    && MOVEMENT_FIX_SHA256.equalsIgnoreCase(hash)
                    && "require=\\ZombieBuddy,\\pz3d".equals(required)) {
                required = required.substring("require=".length());
                diagnostics.add("Corrected audited PZ3D-PATCHES dependency metadata: require="
                        + values.get("require") + " -> require=" + required + " (sha256=" + hash + ")");
            } else {
                throw new IOException("Malformed require metadata in " + info + ": " + required
                        + "; this artifact has no audited dependency correction");
            }
        }
        return new ZombieBuddyMetadata(modId, pkg, info,
                values.get("zbversionmin"), values.get("zbversionmax"),
                Boolean.parseBoolean(values.getOrDefault("javapreload", "false")),
                parseModIds(required), parseModIds(values.get("loadafter")),
                values.get("versionmin"), values.get("versionmax"), values, diagnostics);
    }

    private static List<String> parseModIds(String value) {
        if (value == null) return List.of();
        LinkedHashSet<String> result = new LinkedHashSet<>();
        for (String part : value.split(",")) {
            String id = normalizeOwnerId(part);
            if (!id.isBlank()) result.add(id);
        }
        return List.copyOf(result);
    }

    private static String normalizeOwnerId(String value) {
        String id = value.trim();
        if (id.length() >= 2 && ((id.startsWith("\"") && id.endsWith("\""))
                || (id.startsWith("'") && id.endsWith("'")))) id = id.substring(1, id.length() - 1).trim();
        while (id.startsWith("\\")) id = id.substring(1).trim();
        return id;
    }

    public static Path selectVersionDirectory(Path root, String version) throws IOException {
        Path selected = root.resolve("42");
        if (!Files.isDirectory(root) || version == null || !version.matches("42(\\.[0-9]+){0,2}")) return selected;
        FJLVersion current = numericVersion(version);
        FJLVersion best = FJLVersion.parse("42.0.0");
        try (var children = Files.list(root)) {
            for (Path child : children.filter(Files::isDirectory).toList()) {
                String name = child.getFileName().toString();
                if (!name.matches("42(\\.[0-9]+){0,2}")) continue;
                FJLVersion candidate = numericVersion(name);
                if (candidate.compareTo(current) <= 0 && (candidate.compareTo(best) > 0
                        || (candidate.compareTo(best) == 0 && !Files.isDirectory(selected)))) {
                    best = candidate;
                    selected = child;
                }
            }
        }
        return selected;
    }

    private static FJLVersion numericVersion(String version) {
        String[] parts = version.split("\\.");
        return FJLVersion.parse(parts[0] + "." + (parts.length > 1 ? parts[1] : "0")
                + "." + (parts.length > 2 ? parts[2] : "0"));
    }

    public static Map<String, String> readInfo(Path info) throws IOException {
        Map<String, String> values = new LinkedHashMap<>();
        if (!Files.isRegularFile(info)) return values;
        for (String raw : Files.readAllLines(info, StandardCharsets.UTF_8)) {
            String line = raw.replace("\uFEFF", "").trim();
            int equals = line.indexOf('=');
            if (equals < 1 || line.startsWith("#")) continue;
            String value = line.substring(equals + 1).trim();
            if (!value.isBlank()) values.putIfAbsent(line.substring(0, equals).trim().toLowerCase(Locale.ROOT), value);
        }
        return values;
    }
}
