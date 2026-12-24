package com.fadedmods.fjl.transform;

import com.fadedmods.fjl.api.FJLLogger;
import com.fadedmods.fjl.api.LaunchJarFingerprint;
import com.fadedmods.fjl.transform.compat.GameBuildReader;

import java.io.IOException;
import java.io.InputStream;
import java.nio.ByteBuffer;
import java.nio.charset.CodingErrorAction;
import java.nio.charset.StandardCharsets;
import java.nio.file.Files;
import java.nio.file.LinkOption;
import java.nio.file.Path;
import java.nio.file.attribute.BasicFileAttributes;
import java.security.MessageDigest;
import java.security.NoSuchAlgorithmException;
import java.util.ArrayList;
import java.util.Collections;
import java.util.HexFormat;
import java.util.LinkedHashMap;
import java.util.List;
import java.util.Locale;
import java.util.Map;
import java.util.Optional;
import java.util.Set;
import java.util.TreeMap;
import java.util.regex.Pattern;
import java.util.zip.ZipEntry;
import java.util.zip.ZipFile;

/**
 * Immutable, data-only startup selection of unchanged PZ Optimized owned classes.
 * The game jar is hashed once and selected stock bytes are captured before any
 * plugin can initialize. No lookup here loads a game class or changes a file.
 */
public final class StartupPayloadPolicy {
    private static final Pattern OWNED_PATH = Pattern.compile("[A-Za-z0-9_$/.-]+");
    public static final String RECORD = "pzoptimized-installed.txt";
    private static final String INFO = "com/fadedmods/pzoptimized/optimization/build-info.properties";
    private static final String INVENTORY = "pzoptimized-files.txt";
    private static final int MAX_RECORD = 2 * 1024 * 1024;
    private static final int MAX_INFO = 256 * 1024;
    private static final int MAX_FILE = 16 * 1024 * 1024;
    private static final long MAX_PAYLOAD = 256L * 1024 * 1024;
    private static final long MAX_JAR = 512L * 1024 * 1024;
    private static final int MAX_FILES = 8192;
    private static final int MAX_SAMPLES = 12;
    private static final Set<String> HEADERS = Set.of("writer", "schemaVersion", "game.revision",
            "game.jar.sha256", "game.build", "files.count", "files.sha256");
    private static final String JAR421 = "e1a69eb743ede60b213a0fe7f8b83d4fcab773036d256cc4543a336f3b058a33";
    private static final String JAR422 = "90c54b84ebc160ae053cbefe30c7713826ca4fdb4934fde53c9ebde0ff9892f3";

    // Reviewed canonical (path + space + digest + LF, sorted) inventories. These
    // are migration identities, never a writer-name-only trust exception.
    // 0.3.1: published PZOptimized-v0.3.1.zip (release-20261022 staging).
    // 0.4.0: the exact dual payloads in the 2026-10-27 handoff.
    private static final List<Legacy> LEGACY = List.of(
            new Legacy("0.3.1 / 42.21", 761, "acefeff6952ab9babe2ce2c47db282841b2d3313de6be4689bdbfa000d532395",
                    "d7d6b0f253c80df46aa189aedb10265785b6e86ee7e11a30461fab46284cc538", "4a0e9546ec", JAR421, "42.21.0"),
            new Legacy("0.4.0 / 42.21", 761, "365836e9058b649d7fc53ce5a2fe02e73ebed796d1a4ba392fc3938bceea3b8a",
                    "e63b8a1b0f27ca2f90198830b11b1f0266b91e960ee877aab49f54f3a81f6d42", "4a0e9546ec", JAR421, "42.21.0"),
            new Legacy("0.4.0 / 42.22", 552, "60c84f72751cb892a51946d6fdf034d169ddf64a72b0978d0bd2c93087c01b24",
                    "db6b6fe80e6022936a1539c7385217cc3c8bd13f2be788f36e17ff09efdbe2a8", "e013dbb529", JAR422, "42.22.0"));

    private final Path classRoot;
    private final Map<String, byte[]> stock;
    private final Map<String, Object> diagnostics;

    private StartupPayloadPolicy(Path classRoot, Map<String, byte[]> stock, Map<String, Object> diagnostics) {
        this.classRoot = classRoot;
        this.stock = Collections.unmodifiableMap(new LinkedHashMap<>(stock));
        this.diagnostics = Collections.unmodifiableMap(new LinkedHashMap<>(diagnostics));
    }

    public static StartupPayloadPolicy create(Path gameRoot, boolean enabled, FJLLogger logger) {
        Builder b = new Builder(enabled);
        try {
            if (gameRoot == null) throw new IOException("game root unavailable");
            Path root = gameRoot.toAbsolutePath().normalize();
            b.classRoot = root;
            checkRoot(root);
            Map<String, BasicFileAttributes> evidence = new LinkedHashMap<>();
            // PZ Optimized writes its ownership record and owned paths next to the
            // game jar's classpath root: the install root on Windows/macOS, but
            // java/ on the Linux dedicated layout (java/projectzomboid.jar).
            Path payload = payloadRoot(root);
            b.classRoot = payload;
            b.payloadRoot = payload.equals(root) ? "." : root.relativize(payload).toString().replace('\\', '/');
            boolean hasRecord = Files.exists(payload.resolve(RECORD), LinkOption.NOFOLLOW_LINKS);
            if (enabled && !hasRecord) {
                // Nothing is owned, so nothing can be guarded: the jar identity is
                // diagnostic only and an unresolvable jar must not reject startup.
                b.state = "NO_RECORD";
                b.message = "No PZ Optimized ownership record; ordinary class selection retained.";
                try {
                    String rel = gameJar(root);
                    b.jarPath = rel;
                    Path jar = secure(root, rel);
                    identify(b, hashFile(jar, MAX_JAR), jar);
                } catch (IOException | RuntimeException ignored) {
                    b.actualHash = "unavailable";
                }
                checkRoot(root);
                return finishAndLog(b, enabled, logger);
            }
            String jarRel = gameJar(root);
            b.jarPath = jarRel;
            Path jar = secure(root, jarRel);
            BasicFileAttributes jarBefore = attributes(jar);
            identify(b, hashFile(jar, MAX_JAR), jar);
            if (!enabled) {
                b.state = "DISABLED";
                b.message = "Startup payload guard explicitly disabled by developer setting; stale loose classes may be selected.";
            } else if (!hasRecord) {
                b.state = "NO_RECORD";
                b.message = "No PZ Optimized ownership record; ordinary class selection retained.";
            } else {
                Parsed record = parse(utf8(readOwned(payload, RECORD, MAX_RECORD, evidence)));
                b.owner = "PZOptimized";
                b.schema = record.schema;
                b.expectedHash = record.hash;
                b.expectedRevision = record.revision;
                b.expectedBuild = record.build;
                byte[] metadata = null;
                byte[] inventory = null;
                long total = 0;
                List<String> unchangedClasses = new ArrayList<>();
                for (var row : record.files.entrySet()) {
                    byte[] bytes;
                    try {
                        bytes = readOwned(payload, row.getKey(), row.getKey().equals(INFO) ? MAX_INFO : MAX_FILE, evidence);
                    } catch (IOException failure) {
                        b.edited++;
                        sample(b.editedSamples, row.getKey());
                        throw new IOException("Owned file unavailable or redirected: " + row.getKey(), failure);
                    }
                    total += bytes.length;
                    if (total > MAX_PAYLOAD) throw new IOException("owned payload exceeds byte limit");
                    if (!hash(bytes).equals(row.getValue())) {
                        b.edited++;
                        sample(b.editedSamples, row.getKey());
                    } else if (row.getKey().endsWith(".class")) {
                        unchangedClasses.add(row.getKey());
                    }
                    if (row.getKey().equals(INFO)) metadata = bytes;
                    if (row.getKey().equals(INVENTORY)) inventory = bytes;
                }
                if (metadata == null || inventory == null) throw new IOException("complete build-info and file inventory are required");
                Map<String, String> info = properties(utf8(metadata));
                if (record.schema == 1) {
                    String canonical = hash(rows(new TreeMap<>(record.files)).getBytes(StandardCharsets.UTF_8));
                    Legacy legacy = LEGACY.stream().filter(l -> l.count == record.files.size()
                            && l.inventory.equals(canonical) && l.metadata.equals(record.files.get(INFO))).findFirst()
                            .orElseThrow(() -> new IOException("legacy ownership inventory is not a reviewed published payload"));
                    b.migration = legacy.name;
                    b.expectedHash = legacy.hash;
                    b.expectedRevision = legacy.revision;
                    b.expectedBuild = legacy.build;
                }
                if (!b.expectedRevision.equals(info.get("revision")) || !b.expectedHash.equals(info.get("jar.sha256"))
                        || record.schema == 2 && !b.expectedBuild.equals(info.get("payload.pzBuild"))) {
                    throw new IOException("installed build-info does not match ownership identity");
                }
                validateInventory(utf8(inventory), record.files.keySet());
                // Preserve edits individually, but only after the entire record and
                // metadata have established ownership. Never reinterpret an edited
                // metadata/inventory file as an authority for the other files.
                if (!hash(metadata).equals(record.files.get(INFO)) || !hash(inventory).equals(record.files.get(INVENTORY))) {
                    throw new IOException("ownership metadata or inventory was edited");
                }
                if (b.expectedHash.equals(b.actualHash)) {
                    b.state = b.edited == 0 ? "MATCHING" : "MATCHING_WITH_EDITS";
                    b.message = "Payload matches the exact game jar; optimized and edited loose files retain ordinary selection.";
                } else {
                    try (ZipFile zip = new ZipFile(jar.toFile())) {
                        long captured = 0;
                        for (String path : unchangedClasses) {
                            ZipEntry entry = zip.getEntry(path);
                            if (entry == null || entry.isDirectory()) {
                                b.unresolved++;
                                sample(b.unresolvedSamples, path);
                                continue;
                            }
                            byte[] bytes;
                            try (InputStream stream = zip.getInputStream(entry)) {
                                bytes = bounded(stream, MAX_FILE);
                            }
                            captured += bytes.length;
                            if (captured > MAX_PAYLOAD) throw new IOException("stock class snapshot exceeds byte limit");
                            if (bytes.length < 4 || ByteBuffer.wrap(bytes).getInt() != 0xcafebabe) {
                                throw new IOException("current jar contains malformed class: " + path);
                            }
                            b.stock.put(path.substring(0, path.length() - 6), bytes);
                            sample(b.bypassedSamples, path);
                        }
                    }
                    b.state = "STALE_GUARDED";
                    b.message = "Stale PZ Optimized payload: selected current game-jar bytes for " + b.stock.size()
                            + " unchanged owned classes. Update or safely remove PZ Optimized using its maintenance tools. "
                            + b.edited + " edited files preserved; " + b.unresolved
                            + " obsolete classes remain unresolved and may still prevent startup. No files were changed.";
                }
            }
            for (var entry : evidence.entrySet()) {
                unchanged(entry.getValue(), attributes(secure(payload, entry.getKey())),
                        "ownership evidence changed during startup: " + entry.getKey());
            }
            unchanged(jarBefore, attributes(secure(root, jarRel)), "game jar changed during startup snapshot");
            if (!payload.equals(root)) checkRoot(payload);
            checkRoot(root);
        } catch (IOException | RuntimeException failure) {
            b.stock.clear();
            b.bypassedSamples.clear();
            b.validationFailures++;
            b.state = enabled ? "REJECTED" : "DISABLED";
            b.message = (enabled ? "Payload guard could not validate ownership; existing loose files preserved: "
                    : "Startup payload guard explicitly disabled; jar inspection failed: ") + failure.getMessage()
                    + ". Review PZ Optimized maintenance status; recovery is not established.";
        }
        return finishAndLog(b, enabled, logger);
    }

    /**
     * Keep ownership and loose-file lookup on the game jar's classpath root.
     * A legacy record at the launcher root still covers older Linux installs
     * until a repair creates the canonical record beside the game jar.
     */
    static Path payloadRoot(Path root) {
        try {
            Path classes = secure(root, gameJar(root)).getParent();
            if (classes != null && !classes.equals(root)
                    && (Files.exists(classes.resolve(RECORD), LinkOption.NOFOLLOW_LINKS)
                    || !Files.exists(root.resolve(RECORD), LinkOption.NOFOLLOW_LINKS))) {
                return classes;
            }
        } catch (IOException | RuntimeException unavailable) {
            // An unavailable game jar keeps the existing install-root lookup.
        }
        return root;
    }

    private static void identify(Builder b, String sha, Path jar) {
        b.actualHash = sha;
        b.actualRevision = JAR421.equals(sha) ? "4a0e9546ec" : JAR422.equals(sha) ? "e013dbb529" : "unknown";
        b.actualBuild = JAR421.equals(sha) ? "42.21.0" : JAR422.equals(sha) ? "42.22.0" : "unknown";
        try {
            GameBuildReader.read(jar).ifPresent(build -> {
                b.actualBuild = build.getVersion();
                b.actualRevision = build.getRevision();
            });
        } catch (IOException ignored) {
            // The hash comparison remains authoritative for payload ownership.
        }
    }

    public static Optional<Path> locateGameJar(Path gameRoot) {
        Path root = gameRoot.toAbsolutePath().normalize();
        try {
            return Optional.of(root.resolve(gameJar(root)));
        } catch (IOException unavailable) {
            return Optional.empty();
        }
    }

    /**
     * Resolves the game jar relative to the install root without loading any game
     * class: first the JVM classpath location of a core game class resource, then
     * the Windows/macOS-style root jar, then the Linux dedicated server java/ jar.
     */
    static String gameJar(Path root) throws IOException {
        List<String> candidates = new ArrayList<>();
        String fromCodeSource = codeSourceJar(root, ClassLoader.getSystemClassLoader());
        if (fromCodeSource != null) candidates.add(fromCodeSource);
        candidates.add("projectzomboid.jar");
        candidates.add("ProjectZomboid.jar");
        candidates.add("java/projectzomboid.jar");
        candidates.add("projectzomboid/projectzomboid.jar");
        for (String app : List.of("", "Project Zomboid.app/", "ProjectZomboid.app/")) {
            candidates.add(app + "Contents/Java/projectzomboid.jar");
            candidates.add(app + "Contents/Java/ProjectZomboid.jar");
            candidates.add(app + "Contents/Resources/Java/projectzomboid.jar");
        }
        for (String candidate : candidates) {
            Path path = root.resolve(candidate);
            if (Files.isRegularFile(path, LinkOption.NOFOLLOW_LINKS)) return candidate;
        }
        throw new IOException("game jar not found (checked " + String.join(", ", candidates) + ")");
    }

    static String codeSourceJar(Path root, ClassLoader loader) {
        try {
            if (loader == null) return null;
            java.net.URL url = loader.getResource("zombie/GameWindow.class");
            if (url == null || !"jar".equals(url.getProtocol())) return null;
            String spec = url.getPath();
            int bang = spec.indexOf("!/");
            if (bang < 0) return null;
            Path jar = Path.of(new java.net.URI(spec.substring(0, bang))).toAbsolutePath().normalize();
            if (!jar.startsWith(root) || jar.equals(root)) return null;
            String rel = root.relativize(jar).toString().replace('\\', '/');
            validatePath(rel);
            return rel;
        } catch (Exception unavailable) {
            return null;
        }
    }

    private static StartupPayloadPolicy finishAndLog(Builder b, boolean enabled, FJLLogger logger) {
        StartupPayloadPolicy result = b.finish();
        if (logger != null) {
            String detail = "Payload guard " + b.state + ": jar=" + b.jarPath + ", record dir=" + b.payloadRoot + ", actual jar=" + b.actualHash
                    + ", expected=" + b.expectedHash + ", owner=" + b.owner + ", schema=" + b.schema;
            if (b.state.equals("STALE_GUARDED") || b.state.equals("REJECTED") || !enabled) {
                logger.warn(detail);
                logger.warn(b.message);
            } else logger.info(detail + "; " + b.message);
        }
        return result;
    }

    /** Returns a defensive copy of the startup stock bytes, or null for ordinary selection. */
    public byte[] guardedClassBytes(String name) {
        if (name == null) return null;
        String internal = name.replace('.', '/');
        byte[] bytes = stock.get(internal);
        return bytes == null ? null : bytes.clone();
    }

    Path classRoot() { return classRoot; }

    /** Locates an ordinary loose class using the same startup root as runtime selection. */
    public Path findLooseClass(String internalName) {
        return InstalledClassOverrideStage.findInClassRoot(classRoot, internalName);
    }

    public Map<String, Object> diagnostics() { return diagnostics; }

    private static Parsed parse(String text) throws IOException {
        if (!text.endsWith("\n")) throw new IOException("truncated ownership record (missing final LF)");
        Map<String, String> headers = new LinkedHashMap<>();
        Map<String, String> files = new LinkedHashMap<>();
        Set<String> folded = new java.util.HashSet<>();
        boolean inRows = false;
        for (String raw : text.split("\n", -1)) {
            String line = raw.endsWith("\r") ? raw.substring(0, raw.length() - 1) : raw;
            if (line.length() > 4096) throw new IOException("ownership line exceeds limit");
            if (line.isEmpty()) continue;
            if (line.startsWith("#")) {
                if (inRows) throw new IOException("ownership headers after file rows");
                int eq = line.indexOf('=');
                if (eq < 0) continue;
                String key = line.substring(1, eq).trim();
                if (HEADERS.contains(key)) {
                    if (!line.startsWith("# " + key + "=") || headers.putIfAbsent(key, line.substring(eq + 1)) != null)
                        throw new IOException("malformed or duplicate ownership header: " + key);
                } else if (!key.equals("revision")) throw new IOException("foreign ownership header: " + key);
                continue;
            }
            inRows = true;
            int split = line.indexOf(' ');
            if (split <= 0 || !line.substring(split + 1).matches("[0-9a-f]{64}")) throw new IOException("malformed ownership row");
            String path = line.substring(0, split);
            validatePath(path);
            if (!folded.add(path.toLowerCase(Locale.ROOT)) || files.putIfAbsent(path, line.substring(split + 1)) != null)
                throw new IOException("duplicate ownership path: " + path);
            if (files.size() > MAX_FILES) throw new IOException("ownership file count exceeds limit");
        }
        if (!"PZOptimized".equals(headers.get("writer"))) throw new IOException("foreign or missing ownership writer");
        if (files.isEmpty()) throw new IOException("empty ownership inventory");
        String schema = headers.getOrDefault("schemaVersion", "1");
        if (!schema.equals("1") && !schema.equals("2")) throw new IOException("unsupported ownership schema");
        if (schema.equals("1")) {
            if (headers.keySet().stream().anyMatch(k -> k.startsWith("game.") || k.startsWith("files.")))
                throw new IOException("incomplete versioned ownership record");
            return new Parsed(1, "", "", "", files);
        }
        if (!headers.keySet().equals(HEADERS) || !headers.get("game.revision").matches("[0-9a-f]{10}")
                || !headers.get("game.jar.sha256").matches("[0-9a-f]{64}")
                || !headers.get("game.build").matches("[0-9]+(?:\\.[0-9]+){1,3}")
                || !Integer.toString(files.size()).equals(headers.get("files.count"))
                || !hash(rows(files).getBytes(StandardCharsets.UTF_8)).equals(headers.get("files.sha256"))) {
            throw new IOException("invalid or incomplete schema 2 ownership record");
        }
        return new Parsed(2, headers.get("game.revision"), headers.get("game.jar.sha256"), headers.get("game.build"), files);
    }

    private static Map<String, String> properties(String text) throws IOException {
        Map<String, String> values = new LinkedHashMap<>();
        for (String line : text.split("\\R")) {
            if (line.isBlank() || line.startsWith("#")) continue;
            int eq = line.indexOf('=');
            if (eq <= 0 || values.putIfAbsent(line.substring(0, eq), line.substring(eq + 1)) != null)
                throw new IOException("malformed or duplicate build-info property");
        }
        return values;
    }

    private static void validateInventory(String text, Set<String> rows) throws IOException {
        Set<String> paths = new java.util.HashSet<>();
        for (String line : text.split("\\R")) {
            if (line.isEmpty()) continue;
            validatePath(line);
            if (!paths.add(line) || paths.size() > MAX_FILES) throw new IOException("duplicate or oversized payload inventory");
        }
        Set<String> expected = new java.util.HashSet<>(rows);
        expected.remove(INVENTORY);
        if (!paths.equals(expected)) throw new IOException("ownership rows do not cover the complete installed payload inventory");
    }

    private static void validatePath(String path) throws IOException {
        if (path.length() > 512 || !OWNED_PATH.matcher(path).matches() || path.startsWith("/")
                || path.endsWith("/") || path.contains("//")) throw new IOException("unsafe ownership path: " + path);
        for (String part : path.split("/")) {
            if (part.equals(".") || part.equals("..") || part.endsWith(".")) throw new IOException("unsafe ownership path: " + path);
        }
    }

    private static void checkRoot(Path root) throws IOException {
        if (!Files.isDirectory(root, LinkOption.NOFOLLOW_LINKS) || Files.isSymbolicLink(root)
                || !root.toRealPath().equals(root)) throw new IOException("redirected or unavailable game root");
    }

    private static Path secure(Path root, String relative) throws IOException {
        validatePath(relative);
        Path target = root.resolve(relative).normalize();
        if (!target.startsWith(root)) throw new IOException("path outside game root");
        if (Boolean.getBoolean("fjl.startup.sharedChecks") && Files.exists(target, LinkOption.NOFOLLOW_LINKS)
                && !Files.isSymbolicLink(target) && target.toRealPath().equals(target)) return target;
        for (Path part = target; !part.equals(root); part = part.getParent()) {
            if (Files.isSymbolicLink(part) || Files.exists(part, LinkOption.NOFOLLOW_LINKS) && !part.toRealPath().equals(part))
                throw new IOException("redirected payload path: " + relative);
        }
        return target;
    }

    private static BasicFileAttributes attributes(Path path) throws IOException {
        BasicFileAttributes attrs = Files.readAttributes(path, BasicFileAttributes.class, LinkOption.NOFOLLOW_LINKS);
        if (!attrs.isRegularFile() || attrs.isSymbolicLink() || attrs.isOther()) throw new IOException("not a regular file: " + path.getFileName());
        return attrs;
    }

    private static void unchanged(BasicFileAttributes before, BasicFileAttributes after, String message) throws IOException {
        if (before.size() != after.size() || !before.lastModifiedTime().equals(after.lastModifiedTime())
                || !java.util.Objects.equals(before.fileKey(), after.fileKey())) throw new IOException(message);
    }

    private static byte[] readStable(Path file, int limit) throws IOException {
        BasicFileAttributes before = attributes(file);
        if (before.size() > limit) throw new IOException("file exceeds byte limit: " + file.getFileName());
        byte[] bytes;
        try (InputStream stream = Files.newInputStream(file, LinkOption.NOFOLLOW_LINKS)) { bytes = bounded(stream, limit); }
        unchanged(before, attributes(file), "file changed while reading: " + file.getFileName());
        return bytes;
    }

    private static byte[] readOwned(Path root, String relative, int limit,
                                   Map<String, BasicFileAttributes> evidence) throws IOException {
        Path file = secure(root, relative);
        BasicFileAttributes before = attributes(file);
        byte[] bytes = readStable(file, limit);
        // NOFOLLOW on the terminal component alone cannot rule out parent
        // directory redirection between path validation and open. Revalidate
        // the complete chain and evidence after the read and before freezing.
        unchanged(before, attributes(secure(root, relative)), "ownership evidence changed while reading: " + relative);
        evidence.put(relative, before);
        return bytes;
    }

    private static byte[] bounded(InputStream stream, int limit) throws IOException {
        byte[] bytes = stream.readNBytes(limit + 1);
        if (bytes.length > limit) throw new IOException("input exceeds byte limit");
        return bytes;
    }

    private static String hashFile(Path file, long limit) throws IOException {
        BasicFileAttributes before = attributes(file);
        if (before.size() > limit) throw new IOException("game jar exceeds byte limit");
        String shared = LaunchJarFingerprint.tryHash(file, limit);
        if (shared != null) {
            unchanged(before, attributes(file), "game jar changed while hashing");
            return shared;
        }
        MessageDigest digest = digest();
        long total = 0;
        try (InputStream stream = Files.newInputStream(file, LinkOption.NOFOLLOW_LINKS)) {
            byte[] buffer = new byte[64 * 1024];
            for (int count; (count = stream.read(buffer)) != -1;) {
                total += count;
                if (total > limit) throw new IOException("game jar exceeds byte limit");
                digest.update(buffer, 0, count);
            }
        }
        unchanged(before, attributes(file), "game jar changed while hashing");
        return HexFormat.of().formatHex(digest.digest());
    }

    private static String utf8(byte[] bytes) throws IOException {
        return StandardCharsets.UTF_8.newDecoder().onMalformedInput(CodingErrorAction.REPORT)
                .onUnmappableCharacter(CodingErrorAction.REPORT).decode(ByteBuffer.wrap(bytes)).toString();
    }

    private static String rows(Map<String, String> files) {
        StringBuilder out = new StringBuilder();
        files.forEach((path, sha) -> out.append(path).append(' ').append(sha).append('\n'));
        return out.toString();
    }

    private static MessageDigest digest() {
        try { return MessageDigest.getInstance("SHA-256"); }
        catch (NoSuchAlgorithmException impossible) { throw new IllegalStateException(impossible); }
    }
    private static String hash(byte[] bytes) { return HexFormat.of().formatHex(digest().digest(bytes)); }
    private static void sample(List<String> list, String path) { if (list.size() < MAX_SAMPLES) list.add(path); }
    private record Parsed(int schema, String revision, String hash, String build, Map<String, String> files) { }
    private record Legacy(String name, int count, String inventory, String metadata, String revision, String hash, String build) { }

    private static final class Builder {
        final boolean enabled;
        final Map<String, byte[]> stock = new LinkedHashMap<>();
        String state = "REJECTED", message = "", owner = "unknown", actualHash = "unavailable", expectedHash = "unknown";
        Path classRoot;
        String payloadRoot = ".";
        String jarPath = "unresolved", actualRevision = "unknown", expectedRevision = "unknown", actualBuild = "unknown", expectedBuild = "unknown", migration = "none";
        int schema, edited, unresolved, validationFailures;
        final List<String> editedSamples = new ArrayList<>(), unresolvedSamples = new ArrayList<>(), bypassedSamples = new ArrayList<>();
        Builder(boolean enabled) { this.enabled = enabled; }
        StartupPayloadPolicy finish() {
            Map<String, Object> d = new LinkedHashMap<>();
            d.put("enabled", enabled); d.put("developerOptOut", !enabled); d.put("state", state);
            d.put("owner", owner); d.put("schema", schema); d.put("legacyMigration", migration);
            d.put("gameJarPath", jarPath); d.put("payloadRoot", payloadRoot); d.put("actualJarSha256", actualHash); d.put("expectedJarSha256", expectedHash);
            d.put("actualRevision", actualRevision); d.put("expectedRevision", expectedRevision);
            d.put("actualBuild", actualBuild); d.put("expectedBuild", expectedBuild);
            d.put("bypassedClassCount", stock.size()); d.put("editedCount", edited); d.put("unresolvedCount", unresolved);
            d.put("validationFailureCount", validationFailures);
            d.put("bypassedSamples", List.copyOf(bypassedSamples)); d.put("editedSamples", List.copyOf(editedSamples));
            d.put("unresolvedSamples", List.copyOf(unresolvedSamples)); d.put("message", message);
            if (state.equals("STALE_GUARDED") || state.equals("REJECTED") || !enabled) d.put("recoveryMessage", message);
            d.put("selectionScope", "immutable-startup-snapshot");
            return new StartupPayloadPolicy(classRoot, stock, d);
        }
    }
}
