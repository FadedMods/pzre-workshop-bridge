package com.fadedmods.fjl.core.server;

import com.fadedmods.fjl.api.FJLEnvironment;
import com.fadedmods.fjl.api.FJLVersion;
import com.fadedmods.fjl.api.LoaderConstants;
import com.fadedmods.fjl.core.config.LoaderBootstrapConfig;
import com.fadedmods.fjl.core.log.FJLLoggerImpl;
import com.fadedmods.fjl.core.path.FJLPathsImpl;
import com.google.gson.Gson;
import com.google.gson.GsonBuilder;

import java.io.BufferedInputStream;
import java.io.IOException;
import java.io.InputStream;
import java.net.HttpURLConnection;
import java.net.URI;
import java.nio.charset.StandardCharsets;
import java.nio.file.AtomicMoveNotSupportedException;
import java.nio.file.FileStore;
import java.nio.file.Files;
import java.nio.file.Path;
import java.nio.file.StandardCopyOption;
import java.security.MessageDigest;
import java.time.Instant;
import java.time.ZoneOffset;
import java.time.format.DateTimeFormatter;
import java.util.ArrayList;
import java.util.Comparator;
import java.util.LinkedHashMap;
import java.util.LinkedHashSet;
import java.util.List;
import java.util.Locale;
import java.util.Map;
import java.util.Objects;
import java.util.Set;
import java.util.zip.ZipEntry;
import java.util.zip.ZipInputStream;

/**
 * Server-only manifest updater for hosted dedicated servers.
 *
 * <p>This is deliberately dormant unless a server-manifest-sync.json config exists
 * and contains {@code "enabled": true}. It does not run on clients.</p>
 */
public final class ServerManifestSync {

    private static final Gson GSON = new GsonBuilder().setPrettyPrinting().create();
    private static final DateTimeFormatter STAMP =
            DateTimeFormatter.ofPattern("yyyyMMdd-HHmmss").withZone(ZoneOffset.UTC);
    private static final String PROP_CONFIG = "fjl.serverSync.config";
    private static final String ENV_CONFIG = "FJL_SERVER_SYNC_CONFIG";
    private static final String PROP_FORCE = "fjl.serverSync.force";

    private ServerManifestSync() {
    }

    public static void runIfConfigured(
            FJLLoggerImpl parentLogger,
            FJLPathsImpl paths,
            LoaderBootstrapConfig bootstrapConfig,
            FJLEnvironment environment
    ) throws Exception {
        FJLLoggerImpl logger = (FJLLoggerImpl) parentLogger.getChild("ServerSync");
        Path configFile = findConfig(paths);
        if (configFile == null) {
            logger.debug("No server manifest sync config found; skipping");
            return;
        }

        SyncConfig config = GSON.fromJson(Files.readString(configFile, StandardCharsets.UTF_8), SyncConfig.class);
        if (config == null || !config.enabled) {
            logger.info("Server manifest sync config present but disabled: " + configFile);
            return;
        }

        boolean forced = truthy(System.getProperty(PROP_FORCE)) || config.forceServerSync;
        if (!forced && environment != FJLEnvironment.SERVER) {
            logger.warn("Server manifest sync is configured but this launch is not a dedicated server; skipping");
            return;
        }
        if (forced && environment != FJLEnvironment.SERVER) {
            logger.warn("Server manifest sync force-enabled by config/property; running despite detected environment="
                    + environment);
        }

        try {
            new Runner(logger, paths, bootstrapConfig, configFile, config).run();
        } catch (Exception e) {
            if (config.failOnError) {
                throw e;
            }
            logger.error("Server manifest sync failed; continuing without applying remaining updates", e);
        }
    }

    private static Path findConfig(FJLPathsImpl paths) {
        String explicit = firstNonBlank(System.getProperty(PROP_CONFIG), System.getenv(ENV_CONFIG));
        if (explicit != null) {
            Path p = Path.of(explicit).toAbsolutePath().normalize();
            return Files.isRegularFile(p) ? p : null;
        }
        List<Path> candidates = List.of(
                paths.getLoaderHome().resolve("config").resolve("server-manifest-sync.json"),
                paths.getGameRoot().resolve(LoaderConstants.LOADER_DIR_NAME).resolve("config").resolve("server-manifest-sync.json")
        );
        for (Path p : candidates) {
            if (Files.isRegularFile(p)) {
                return p.toAbsolutePath().normalize();
            }
        }
        return null;
    }

    private static final class Runner {
        private final FJLLoggerImpl logger;
        private final FJLPathsImpl paths;
        private final LoaderBootstrapConfig bootstrapConfig;
        private final Path configFile;
        private final SyncConfig config;

        private Runner(
                FJLLoggerImpl logger,
                FJLPathsImpl paths,
                LoaderBootstrapConfig bootstrapConfig,
                Path configFile,
                SyncConfig config
        ) {
            this.logger = logger;
            this.paths = paths;
            this.bootstrapConfig = bootstrapConfig;
            this.configFile = configFile;
            this.config = config;
        }

        private void run() throws Exception {
            if (isBlank(config.manifestUrl)) {
                logger.warn("Server manifest sync missing manifestUrl in " + configFile);
                return;
            }

            Path modsDir = configuredPath(config.modsDir, paths.getModsDir());
            Files.createDirectories(modsDir);
            Path workRoot = configuredPath(config.workDir, paths.getLoaderHome().resolve("server-sync"));
            Files.createDirectories(workRoot);
            Path backupRoot = backupRootFor(modsDir);
            int relocatedBackups = relocateLegacyBackups(modsDir, backupRoot);
            if (relocatedBackups > 0) {
                logger.info("Moved " + relocatedBackups
                        + " legacy server-sync backup(s) out of the live mods directory to " + backupRoot);
            }
            Path stateFile = configuredPath(config.stateFile, workRoot.resolve("state.json"));

            Set<String> wanted = wantedModIds();
            if (wanted.isEmpty()) {
                logger.warn("Server manifest sync has no modIds and could not read server Mods=; skipping");
                return;
            }

            logger.info("Server manifest sync checking " + wanted.size() + " mod(s) from " + config.manifestUrl);
            HostedManifest manifest = readJson(config.manifestUrl, HostedManifest.class);
            Map<String, HostedMod> byId = indexManifest(manifest);
            Map<String, Object> state = new LinkedHashMap<>();
            List<Map<String, Object>> synced = new ArrayList<>();
            int changed = 0;
            for (String id : wanted) {
                HostedMod mod = byId.get(id.toLowerCase(Locale.ROOT));
                if (mod == null) {
                    logger.warn("Manifest does not contain requested server mod id: " + id);
                    continue;
                }
                if (syncOne(modsDir, workRoot, backupRoot, mod)) {
                    changed++;
                    synced.add(Map.of(
                            "id", mod.id,
                            "server_mod_id", firstNonBlank(mod.server_mod_id, mod.id),
                            "name", firstNonBlank(mod.name, mod.id),
                            "version", firstNonBlank(mod.version, ""),
                            "synced_at", Instant.now().toString()
                    ));
                }
            }

            state.put("manifestUrl", config.manifestUrl);
            state.put("checkedAt", Instant.now().toString());
            state.put("changedCount", changed);
            state.put("synced", synced);
            Files.createDirectories(stateFile.getParent());
            Files.writeString(stateFile, GSON.toJson(state) + "\n", StandardCharsets.UTF_8);
            logger.info("Server manifest sync complete; changed=" + changed + ", state=" + stateFile);
        }

        private Set<String> wantedModIds() {
            Set<String> result = new LinkedHashSet<>();
            if (config.modIds != null) {
                for (String id : config.modIds) {
                    if (!isBlank(id)) {
                        result.add(id.trim());
                    }
                }
            }
            if (!result.isEmpty()) {
                return result;
            }
            result.addAll(readServerIniMods());
            return result;
        }

        private List<String> readServerIniMods() {
            List<String> ids = new ArrayList<>();
            Path serverDir = paths.getZomboidHome().resolve("Server");
            if (!Files.isDirectory(serverDir)) {
                return ids;
            }
            List<Path> candidates = new ArrayList<>();
            String serverName = firstNonBlank(config.serverName, bootstrapConfig.getServerName(), "servertest");
            candidates.add(serverDir.resolve(serverName + ".ini"));
            try (var stream = Files.list(serverDir)) {
                stream.filter(p -> p.getFileName().toString().toLowerCase(Locale.ROOT).endsWith(".ini"))
                        .sorted()
                        .forEach(candidates::add);
            } catch (IOException e) {
                logger.warn("Failed to list server ini files under " + serverDir, e);
            }
            Set<Path> seen = new LinkedHashSet<>();
            for (Path ini : candidates) {
                if (!seen.add(ini.toAbsolutePath().normalize()) || !Files.isRegularFile(ini)) {
                    continue;
                }
                try {
                    for (String line : Files.readAllLines(ini, StandardCharsets.UTF_8)) {
                        String trimmed = line.trim();
                        if (!trimmed.regionMatches(true, 0, "Mods=", 0, "Mods=".length())) {
                            continue;
                        }
                        String value = trimmed.substring("Mods=".length());
                        for (String part : value.split("[;,]")) {
                            if (!part.isBlank()) {
                                ids.add(part.trim());
                            }
                        }
                        if (!ids.isEmpty()) {
                            logger.info("Read " + ids.size() + " server mod id(s) from " + ini);
                            return ids;
                        }
                    }
                } catch (IOException e) {
                    logger.warn("Failed to read server ini " + ini, e);
                }
            }
            return ids;
        }

        private boolean syncOne(Path modsDir, Path workRoot, Path backupRoot, HostedMod mod) throws Exception {
            String targetName = firstNonBlank(mod.server_mod_id, mod.id);
            Path current = findCurrentModFolder(modsDir, mod, targetName);
            String localVersion = current == null ? null : readLocalVersion(current);
            String remoteVersion = firstNonBlank(mod.version, "");
            if (Objects.equals(localVersion, remoteVersion) && current != null) {
                logger.info("Up to date: " + targetName + " v" + remoteVersion);
                return false;
            }
            if (!config.allowDowngrades && isOlderVersion(remoteVersion, localVersion)) {
                logger.warn("Keeping installed " + targetName + " v" + localVersion
                        + "; server manifest offers older v" + remoteVersion);
                return false;
            }

            List<DownloadAsset> assets = assets(mod);
            if (assets.isEmpty()) {
                logger.warn("No downloadable assets for " + targetName);
                return false;
            }
            if (Boolean.TRUE.equals(config.deleteExistingBeforeDownload) && current != null) {
                logger.warn("Deleting existing " + targetName + " before download to free server disk space: " + current);
                deleteTree(current);
                current = null;
            }
            long required = Math.max(0L, mod.required_free_bytes == null ? 0L : mod.required_free_bytes);
            if (required > 0 && !Boolean.TRUE.equals(config.ignoreRequiredFreeBytes)) {
                FileStore store = Files.getFileStore(modsDir);
                long usable = store.getUsableSpace();
                if (usable < required) {
                    throw new IOException(targetName + " needs about " + required
                            + " free bytes, but only " + usable + " are available at " + modsDir);
                }
            } else if (required > 0) {
                logger.info("Ignoring manifest free-space precheck for " + targetName
                        + " because ignoreRequiredFreeBytes is enabled; operating-system disk errors may still abort the update");
            }

            String stamp = STAMP.format(Instant.now());
            Path work = workRoot.resolve(safeName(targetName) + "-" + safeName(remoteVersion) + "-" + stamp);
            Path cache = work.resolve("cache");
            Path staging = work.resolve("staging");
            Files.createDirectories(cache);
            Files.createDirectories(staging);

            logger.info("Updating " + targetName + " from " + (localVersion == null ? "<missing>" : localVersion)
                    + " to " + remoteVersion + " using " + assets.size() + " asset(s)");
            for (DownloadAsset asset : assets) {
                Path zip = cache.resolve(asset.zip_name);
                download(asset.download_url, zip, asset.size_bytes, asset.sha256);
                extractZip(zip, staging);
                if (config.deleteDownloadsAfterExtract == null || config.deleteDownloadsAfterExtract) {
                    Files.deleteIfExists(zip);
                }
            }

            Path prepared = chooseExtractedModFolder(staging, mod, targetName);
            if (prepared == null) {
                throw new IOException("Could not find extracted mod folder for " + targetName + " under " + staging);
            }

            Path target = modsDir.resolve(prepared.getFileName().toString());
            Files.createDirectories(backupRoot);
            Path backup = backupRoot.resolve(prepared.getFileName() + ".fjl-backup-" + stamp);
            installPreparedFolder(prepared, target, backup);
            pruneBackups(backupRoot, prepared.getFileName().toString(),
                    config.keepBackups == null ? 2 : config.keepBackups);
            logger.info("Installed " + targetName + " v" + remoteVersion + " to " + target);
            return true;
        }

        private Path findCurrentModFolder(Path modsDir, HostedMod mod, String targetName) {
            List<String> names = new ArrayList<>();
            names.add(targetName);
            if (!isBlank(mod.id)) {
                names.add(mod.id);
            }
            if (!isBlank(mod.server_mod_id)) {
                names.add(mod.server_mod_id);
            }
            if (!isBlank(mod.name)) {
                names.add(mod.name);
            }
            for (String name : names) {
                Path candidate = modsDir.resolve(name);
                if (Files.isDirectory(candidate)) {
                    return candidate;
                }
            }
            try (var stream = Files.list(modsDir)) {
                List<Path> dirs = stream
                        .filter(Files::isDirectory)
                        .filter(p -> !isServerSyncBackup(p))
                        .toList();
                for (Path dir : dirs) {
                    if (folderModInfoMatches(dir, names)) {
                        return dir;
                    }
                }
            } catch (IOException e) {
                logger.warn("Failed to scan existing server mod folders under " + modsDir, e);
            }
            return null;
        }

        private boolean folderModInfoMatches(Path folder, List<String> names) {
            Set<String> wanted = new LinkedHashSet<>();
            for (String name : names) {
                if (!isBlank(name)) {
                    wanted.add(name.trim().toLowerCase(Locale.ROOT));
                }
            }
            if (wanted.isEmpty()) {
                return false;
            }
            try (var stream = Files.walk(folder, 4)) {
                List<Path> modInfos = stream
                        .filter(p -> p.getFileName().toString().equalsIgnoreCase("mod.info"))
                        .toList();
                for (Path modInfo : modInfos) {
                    for (String line : Files.readAllLines(modInfo, StandardCharsets.UTF_8)) {
                        int eq = line.indexOf('=');
                        if (eq < 1) {
                            continue;
                        }
                        String key = line.substring(0, eq).trim().toLowerCase(Locale.ROOT);
                        if (!key.equals("id") && !key.equals("name")) {
                            continue;
                        }
                        String value = line.substring(eq + 1).trim().toLowerCase(Locale.ROOT);
                        if (wanted.contains(value)) {
                            return true;
                        }
                    }
                }
            } catch (IOException e) {
                logger.warn("Failed to inspect mod.info under " + folder, e);
            }
            return false;
        }

        private String readLocalVersion(Path folder) {
            Path[] preferred = {
                    folder.resolve("42").resolve("mod.info"),
                    folder.resolve("42.20").resolve("mod.info"),
                    folder.resolve("mod.info")
            };
            for (Path p : preferred) {
                String version = readVersionFromModInfo(p);
                if (version != null) {
                    return version;
                }
            }
            try (var stream = Files.walk(folder, 4)) {
                return stream.filter(p -> p.getFileName().toString().equalsIgnoreCase("mod.info"))
                        .map(ServerManifestSync::readVersionFromModInfo)
                        .filter(Objects::nonNull)
                        .findFirst()
                        .orElse(null);
            } catch (IOException e) {
                logger.warn("Failed to inspect local mod version under " + folder, e);
                return null;
            }
        }

        private List<DownloadAsset> assets(HostedMod mod) {
            if (mod.download_parts != null && !mod.download_parts.isEmpty()) {
                return mod.download_parts;
            }
            if (!isBlank(mod.download_url) && !isBlank(mod.zip_name)) {
                DownloadAsset one = new DownloadAsset();
                one.download_url = mod.download_url;
                one.zip_name = mod.zip_name;
                one.size_bytes = mod.size_bytes;
                one.sha256 = mod.sha256;
                return List.of(one);
            }
            return List.of();
        }

        private void download(String url, Path target, Long expectedSize, String expectedSha) throws Exception {
            logger.info("Downloading " + target.getFileName());
            HttpURLConnection connection = (HttpURLConnection) URI.create(url).toURL().openConnection();
            connection.setInstanceFollowRedirects(true);
            connection.setConnectTimeout(config.connectTimeoutMillis == null ? 30000 : config.connectTimeoutMillis);
            connection.setReadTimeout(config.readTimeoutMillis == null ? 120000 : config.readTimeoutMillis);
            connection.setRequestProperty("User-Agent", "FadedJavaLoader-ServerSync/" + LoaderConstants.VERSION);
            int status = connection.getResponseCode();
            if (status < 200 || status >= 300) {
                throw new IOException("HTTP " + status + " downloading " + url);
            }
            MessageDigest digest = MessageDigest.getInstance("SHA-256");
            long total = 0L;
            try (InputStream in = new BufferedInputStream(connection.getInputStream());
                 var out = Files.newOutputStream(target)) {
                byte[] buffer = new byte[1024 * 1024];
                int read;
                while ((read = in.read(buffer)) >= 0) {
                    out.write(buffer, 0, read);
                    digest.update(buffer, 0, read);
                    total += read;
                }
            }
            if (expectedSize != null && expectedSize > 0 && total != expectedSize) {
                throw new IOException(target.getFileName() + " size mismatch; expected "
                        + expectedSize + " got " + total);
            }
            String actualSha = hex(digest.digest());
            if (!isBlank(expectedSha) && !actualSha.equalsIgnoreCase(expectedSha)) {
                throw new IOException(target.getFileName() + " SHA-256 mismatch; expected "
                        + expectedSha + " got " + actualSha);
            }
            logger.info("Verified " + target.getFileName() + " sha256=" + actualSha);
        }

        private void extractZip(Path zip, Path staging) throws IOException {
            logger.info("Extracting " + zip.getFileName());
            try (ZipInputStream zin = new ZipInputStream(new BufferedInputStream(Files.newInputStream(zip)))) {
                ZipEntry entry;
                byte[] buffer = new byte[1024 * 1024];
                while ((entry = zin.getNextEntry()) != null) {
                    String entryName = normalizeZipEntryName(entry.getName());
                    Path out = staging.resolve(entryName).normalize();
                    if (!out.startsWith(staging)) {
                        throw new IOException("Blocked unsafe ZIP entry: " + entry.getName());
                    }
                    // Some Windows ZIP writers store backslashes in the central
                    // directory.  On Linux those are ordinary filename characters,
                    // and ZipEntry.isDirectory() also fails to recognize a trailing
                    // backslash.  Normalize before resolving so hosted-server sync
                    // produces the same tree as the Windows installer.
                    if (entry.isDirectory() || entryName.endsWith("/")) {
                        Files.createDirectories(out);
                        continue;
                    }
                    Files.createDirectories(out.getParent());
                    try (var fileOut = Files.newOutputStream(out)) {
                        int read;
                        while ((read = zin.read(buffer)) >= 0) {
                            fileOut.write(buffer, 0, read);
                        }
                    }
                }
            }
        }

        private Path chooseExtractedModFolder(Path staging, HostedMod mod, String targetName) throws IOException {
            List<String> names = new ArrayList<>();
            names.add(targetName);
            if (!isBlank(mod.id)) {
                names.add(mod.id);
            }
            if (!isBlank(mod.server_mod_id)) {
                names.add(mod.server_mod_id);
            }
            for (String name : names) {
                Path candidate = staging.resolve(name);
                if (Files.isDirectory(candidate)) {
                    return candidate;
                }
            }
            try (var stream = Files.list(staging)) {
                List<Path> dirs = stream.filter(Files::isDirectory).toList();
                return dirs.size() == 1 ? dirs.get(0) : null;
            }
        }

        private void pruneBackups(Path backupRoot, String folderName, int keep) {
            if (keep < 0) {
                return;
            }
            try (var stream = Files.list(backupRoot)) {
                List<Path> backups = stream
                        .filter(p -> p.getFileName().toString().startsWith(folderName + ".fjl-backup-"))
                        .sorted(Comparator.comparing((Path p) -> p.getFileName().toString()).reversed())
                        .toList();
                for (int i = keep; i < backups.size(); i++) {
                    deleteTree(backups.get(i));
                }
            } catch (IOException e) {
                logger.warn("Failed to prune old server-sync backups for " + folderName, e);
            }
        }
    }

    static Path backupRootFor(Path modsDir) {
        Path normalizedMods = modsDir.toAbsolutePath().normalize();
        Path parent = normalizedMods.getParent();
        if (parent == null) {
            throw new IllegalArgumentException("The live mods directory must have a parent: " + normalizedMods);
        }
        return parent.resolve("mod-backups").resolve("fjl-server-sync").normalize();
    }

    static int relocateLegacyBackups(Path modsDir, Path backupRoot) throws IOException {
        if (!Files.isDirectory(modsDir)) {
            return 0;
        }
        Files.createDirectories(backupRoot);
        List<Path> legacyBackups;
        try (var stream = Files.list(modsDir)) {
            legacyBackups = stream
                    .filter(Files::isDirectory)
                    .filter(ServerManifestSync::isServerSyncBackup)
                    .sorted()
                    .toList();
        }
        for (Path legacyBackup : legacyBackups) {
            Path destination = uniqueBackupDestination(backupRoot, legacyBackup.getFileName().toString());
            move(legacyBackup, destination);
        }
        return legacyBackups.size();
    }

    private static Path uniqueBackupDestination(Path backupRoot, String fileName) {
        Path destination = backupRoot.resolve(fileName);
        for (int suffix = 1; Files.exists(destination); suffix++) {
            destination = backupRoot.resolve(fileName + "-legacy-" + suffix);
        }
        return destination;
    }

    private static boolean isServerSyncBackup(Path path) {
        return path.getFileName().toString().toLowerCase(Locale.ROOT).contains(".fjl-backup-");
    }

    static void installPreparedFolder(Path prepared, Path target, Path backup) throws IOException {
        Files.createDirectories(target.getParent());
        Files.createDirectories(backup.getParent());
        boolean madeBackup = false;
        if (Files.exists(target)) {
            move(target, backup);
            madeBackup = true;
        }
        try {
            move(prepared, target);
        } catch (IOException e) {
            if (madeBackup && Files.exists(backup) && !Files.exists(target)) {
                try {
                    move(backup, target);
                } catch (IOException rollback) {
                    e.addSuppressed(rollback);
                }
            }
            throw e;
        }
    }

    static String normalizeZipEntryName(String entryName) {
        return entryName.replace('\\', '/');
    }

    private static boolean isOlderVersion(String candidate, String installed) {
        try {
            return FJLVersion.parse(candidate).compareTo(FJLVersion.parse(installed)) < 0;
        } catch (IllegalArgumentException unorderedVersion) {
            // Catalogs can use labels that cannot be ordered. Preserve their existing sync behavior.
            return false;
        }
    }

    private static <T> T readJson(String url, Class<T> type) throws IOException {
        HttpURLConnection connection = (HttpURLConnection) URI.create(url).toURL().openConnection();
        connection.setInstanceFollowRedirects(true);
        connection.setConnectTimeout(30000);
        connection.setReadTimeout(120000);
        connection.setRequestProperty("User-Agent", "FadedJavaLoader-ServerSync/" + LoaderConstants.VERSION);
        int status = connection.getResponseCode();
        if (status < 200 || status >= 300) {
            throw new IOException("HTTP " + status + " reading " + url);
        }
        try (InputStream in = connection.getInputStream()) {
            return GSON.fromJson(new String(in.readAllBytes(), StandardCharsets.UTF_8), type);
        }
    }

    private static Map<String, HostedMod> indexManifest(HostedManifest manifest) {
        Map<String, HostedMod> result = new LinkedHashMap<>();
        if (manifest == null || manifest.mods == null) {
            return result;
        }
        for (HostedMod mod : manifest.mods) {
            addIndex(result, mod.id, mod);
            addIndex(result, mod.server_mod_id, mod);
        }
        return result;
    }

    private static void addIndex(Map<String, HostedMod> result, String key, HostedMod mod) {
        if (!isBlank(key)) {
            result.put(key.trim().toLowerCase(Locale.ROOT), mod);
        }
    }

    private static void move(Path from, Path to) throws IOException {
        try {
            Files.move(from, to, StandardCopyOption.ATOMIC_MOVE);
        } catch (AtomicMoveNotSupportedException e) {
            Files.move(from, to);
        }
    }

    private static void deleteTree(Path root) throws IOException {
        if (!Files.exists(root)) {
            return;
        }
        try (var stream = Files.walk(root)) {
            for (Path path : stream.sorted(Comparator.reverseOrder()).toList()) {
                Files.deleteIfExists(path);
            }
        }
    }

    private static String readVersionFromModInfo(Path modInfo) {
        if (!Files.isRegularFile(modInfo)) {
            return null;
        }
        try {
            String version = null;
            for (String line : Files.readAllLines(modInfo, StandardCharsets.UTF_8)) {
                int eq = line.indexOf('=');
                if (eq < 1) {
                    continue;
                }
                String key = line.substring(0, eq).trim().toLowerCase(Locale.ROOT);
                String value = line.substring(eq + 1).trim();
                if (key.equals("version") || key.equals("modversion")) {
                    version = value;
                }
            }
            return isBlank(version) ? null : version;
        } catch (IOException e) {
            return null;
        }
    }

    private static Path configuredPath(String value, Path fallback) {
        if (isBlank(value)) {
            return fallback.toAbsolutePath().normalize();
        }
        return Path.of(value).toAbsolutePath().normalize();
    }

    private static String firstNonBlank(String... values) {
        for (String value : values) {
            if (!isBlank(value)) {
                return value.trim();
            }
        }
        return null;
    }

    private static boolean isBlank(String value) {
        return value == null || value.trim().isEmpty();
    }

    private static boolean truthy(String value) {
        if (value == null) {
            return false;
        }
        String v = value.trim().toLowerCase(Locale.ROOT);
        return v.equals("1") || v.equals("true") || v.equals("yes") || v.equals("on");
    }

    private static String safeName(String value) {
        if (isBlank(value)) {
            return "unknown";
        }
        return value.replaceAll("[^A-Za-z0-9._-]+", "_");
    }

    private static String hex(byte[] bytes) {
        StringBuilder sb = new StringBuilder(bytes.length * 2);
        for (byte b : bytes) {
            sb.append(String.format("%02x", b));
        }
        return sb.toString();
    }

    private static final class SyncConfig {
        boolean enabled;
        boolean failOnError;
        String manifestUrl;
        String modsDir;
        String workDir;
        String stateFile;
        String serverName;
        List<String> modIds;
        boolean forceServerSync;
        boolean allowDowngrades;
        Boolean deleteDownloadsAfterExtract;
        Boolean deleteExistingBeforeDownload;
        Boolean ignoreRequiredFreeBytes;
        Integer keepBackups;
        Integer connectTimeoutMillis;
        Integer readTimeoutMillis;
    }

    private static final class HostedManifest {
        List<HostedMod> mods;
    }

    private static final class HostedMod {
        String id;
        String server_mod_id;
        String name;
        String version;
        Long uncompressed_size_bytes;
        Long required_free_bytes;
        String download_url;
        String zip_name;
        Long size_bytes;
        String sha256;
        List<DownloadAsset> download_parts;
    }

    private static final class DownloadAsset {
        String download_url;
        String zip_name;
        Long size_bytes;
        String sha256;
    }
}
