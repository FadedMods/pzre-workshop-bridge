package com.fadedmods.fjl.transform;

import com.fadedmods.fjl.api.FJLLogger;
import org.junit.jupiter.api.BeforeEach;
import org.junit.jupiter.api.Test;
import org.objectweb.asm.ClassWriter;
import org.objectweb.asm.Opcodes;

import java.io.IOException;
import java.lang.reflect.Proxy;
import java.nio.charset.StandardCharsets;
import java.nio.file.Files;
import java.nio.file.Path;
import java.security.MessageDigest;
import java.util.HexFormat;
import java.util.LinkedHashMap;
import java.util.Map;
import java.util.TreeMap;
import java.util.zip.ZipEntry;
import java.util.zip.ZipOutputStream;

import static org.junit.jupiter.api.Assertions.*;
import static org.junit.jupiter.api.Assumptions.assumeTrue;

class StartupPayloadPolicyTest {
    private static final String INFO = "com/fadedmods/pzoptimized/optimization/build-info.properties";
    private static final String TARGET = "zombie/guard/Target.class";
    private static final String OLD = "0".repeat(64);
    private static final FJLLogger LOG = (FJLLogger) Proxy.newProxyInstance(FJLLogger.class.getClassLoader(),
            new Class<?>[]{FJLLogger.class}, (p, m, a) -> m.getName().equals("getChild") ? p : null);
    private Path root;
    private final byte[] stock = clazz("stock");
    private final byte[] loose = clazz("loose");

    @BeforeEach void sandbox() throws IOException {
        Path build = Path.of("build", "payload-policy-tests").toAbsolutePath();
        Files.createDirectories(build);
        root = Files.createTempDirectory(build, "case-");
        jar(stock);
    }

    @Test void staleBytesAreExplicitlyReplacedForBothClasspathOrdersAndSnapshotsAreImmutable() throws Exception {
        fixture(OLD);
        Map<String, String> before = diskHashes();
        StartupPayloadPolicy policy = StartupPayloadPolicy.create(root, true, LOG);
        assertEquals("STALE_GUARDED", policy.diagnostics().get("state"));
        assertEquals(1, policy.diagnostics().get("bypassedClassCount"));
        InstalledClassOverrideStage stage = new InstalledClassOverrideStage(LOG, root, policy);
        assertArrayEquals(stock, stage.transform(null, "zombie/guard/Target", null, null, loose));
        assertArrayEquals(stock, stage.transform(null, "zombie/guard/Target", null, null, stock));
        byte[] returned = policy.guardedClassBytes("zombie.guard.Target");
        returned[0] = 0;
        assertArrayEquals(stock, policy.guardedClassBytes("zombie/guard/Target"));
        assertThrows(UnsupportedOperationException.class, () -> policy.diagnostics().put("state", "bad"));
        assertEquals(before, diskHashes(), "guard must never modify game files");
        // A later PZO cleanup/update or jar replacement cannot split preflight and
        // runtime selection within this JVM's immutable startup snapshot.
        Files.write(root.resolve(TARGET), clazz("later-edit"));
        jar(clazz("later-jar"));
        assertArrayEquals(stock, policy.guardedClassBytes("zombie/guard/Target"));
        assertArrayEquals(stock, stage.transform(null, "zombie/guard/Target", null, null, loose));
    }

    @Test void matchingExactJarKeepsOptimizedOverride() throws Exception {
        fixture(sha(Files.readAllBytes(root.resolve("projectzomboid.jar"))));
        StartupPayloadPolicy policy = StartupPayloadPolicy.create(root, true, LOG);
        assertEquals("MATCHING", policy.diagnostics().get("state"));
        assertNull(policy.guardedClassBytes("zombie/guard/Target"));
        assertArrayEquals(loose, new InstalledClassOverrideStage(LOG, root, policy)
                .transform(null, "zombie/guard/Target", null, null, stock));
    }

    @Test void splitLinuxClasspathSelectsTheOverrideBesideTheGameJar() throws Exception {
        Path launcher = root;
        Path classes = Files.createDirectory(launcher.resolve("java"));
        Files.move(launcher.resolve("projectzomboid.jar"), classes.resolve("projectzomboid.jar"));
        write(TARGET, clazz("old-launcher-root"));
        root = classes;
        fixture(sha(Files.readAllBytes(classes.resolve("projectzomboid.jar"))));

        StartupPayloadPolicy policy = StartupPayloadPolicy.create(launcher, true, LOG);
        assertEquals("MATCHING", policy.diagnostics().get("state"));
        InstalledClassOverrideStage stage = new InstalledClassOverrideStage(LOG, launcher, policy);
        assertEquals(classes.resolve(TARGET), stage.resolve("zombie/guard/Target"));
        assertArrayEquals(loose, stage.transform(null, "zombie/guard/Target", null, null, stock));
        try (var jar = new java.util.jar.JarFile(classes.resolve("projectzomboid.jar").toFile())) {
            assertArrayEquals(loose, stage.readTarget("zombie/guard/Target", jar));
        }
    }

    @Test void developerOptOutIsExplicitAndRetainsExistingSelection() throws Exception {
        fixture(OLD);
        StartupPayloadPolicy policy = StartupPayloadPolicy.create(root, false, LOG);
        assertEquals("DISABLED", policy.diagnostics().get("state"));
        assertEquals(true, policy.diagnostics().get("developerOptOut"));
        assertTrue(policy.diagnostics().get("recoveryMessage").toString().contains("explicitly disabled"));
        assertNull(policy.guardedClassBytes("zombie.guard.Target"));
    }

    @Test void noRecordPreservesUnownedOverrides() throws Exception {
        write(TARGET, loose);
        StartupPayloadPolicy policy = StartupPayloadPolicy.create(root, true, LOG);
        assertEquals("NO_RECORD", policy.diagnostics().get("state"));
        assertArrayEquals(loose, new InstalledClassOverrideStage(LOG, root, policy)
                .transform(null, "zombie/guard/Target", null, null, stock));
    }

    @Test void individuallyEditedAndForeignFilesArePreservedWhileUnchangedOwnedClassesAreGuarded() throws Exception {
        Map<String, byte[]> files = fixture(OLD);
        files.put("zombie/guard/Edited.class", clazz("original"));
        record(files, OLD);
        byte[] edit = clazz("edited");
        write("zombie/guard/Edited.class", edit);
        write("zombie/guard/Foreign.class", clazz("foreign"));
        Map<String, String> before = diskHashes();
        StartupPayloadPolicy policy = StartupPayloadPolicy.create(root, true, LOG);
        assertEquals("STALE_GUARDED", policy.diagnostics().get("state"));
        assertEquals(1, policy.diagnostics().get("editedCount"));
        assertArrayEquals(stock, policy.guardedClassBytes("zombie.guard.Target"));
        assertNull(policy.guardedClassBytes("zombie.guard.Edited"));
        assertNull(policy.guardedClassBytes("zombie.guard.Foreign"));
        assertArrayEquals(edit, new InstalledClassOverrideStage(LOG, root, policy)
                .transform(null, "zombie/guard/Edited", null, null, stock));
        assertEquals(before, diskHashes());
    }

    @Test void absentOwnedClassIsReportedUnresolvedWithoutInventingBytes() throws Exception {
        Map<String, byte[]> files = fixture(OLD);
        files.put("zombie/guard/Removed.class", clazz("removed"));
        record(files, OLD);
        StartupPayloadPolicy policy = StartupPayloadPolicy.create(root, true, LOG);
        assertEquals(1, policy.diagnostics().get("unresolvedCount"));
        assertNull(policy.guardedClassBytes("zombie.guard.Removed"));
        assertTrue(policy.diagnostics().get("message").toString().contains("may still prevent startup"));
    }

    @Test void foreignWriterDuplicateHeaderAndUnsupportedSchemaAreRejected() throws Exception {
        fixture(OLD);
        String good = Files.readString(root.resolve(StartupPayloadPolicy.RECORD));
        for (String bad : new String[]{good.replace("writer=PZOptimized", "writer=Other"),
                good.replace("# writer=PZOptimized\n", "# writer=PZOptimized\n# writer=PZOptimized\n"),
                good.replace("schemaVersion=2", "schemaVersion=3"), good.replace("# schemaVersion=2\n", "")}) {
            Files.writeString(root.resolve(StartupPayloadPolicy.RECORD), bad);
            rejected();
        }
    }

    @Test void truncatedMalformedAndOversizedRecordsAreRejected() throws Exception {
        fixture(OLD);
        String good = Files.readString(root.resolve(StartupPayloadPolicy.RECORD));
        for (String bad : new String[]{good.substring(0, good.length() - 1),
                good.substring(0, good.lastIndexOf('\n', good.length() - 2) + 1),
                good.replace("files.count=3", "files.count=2"),
                good.replaceFirst("files.sha256=[a-f0-9]{64}", "files.sha256=" + OLD),
                good + "# writer=PZOptimized\n", "#".repeat(2 * 1024 * 1024 + 1) + "\n"}) {
            Files.writeString(root.resolve(StartupPayloadPolicy.RECORD), bad);
            rejected();
        }
    }

    @Test void duplicateCaseFoldedTraversalAndAbsoluteRowsAreRejected() throws Exception {
        fixture(OLD);
        String good = Files.readString(root.resolve(StartupPayloadPolicy.RECORD));
        String row = TARGET + " " + sha(loose) + "\n";
        for (String path : new String[]{TARGET, "Zombie/guard/Target.class", "../Target.class", "/Target.class",
                "C:/Target.class", "zombie\\guard\\Target.class", "zombie/./Target.class", "zombie//Target.class"}) {
            Files.writeString(root.resolve(StartupPayloadPolicy.RECORD), good + path + " " + sha(loose) + "\n");
            rejected();
        }
        Files.writeString(root.resolve(StartupPayloadPolicy.RECORD), good.replace(row, row.replace(sha(loose), "bad")));
        rejected();
    }

    @Test void partialInventoryWithRecomputedCountAndDigestIsRejected() throws Exception {
        Map<String, byte[]> files = fixture(OLD);
        // Keep the complete installed path inventory but forge a smaller record.
        String inventory = Files.readString(root.resolve("pzoptimized-files.txt"));
        files.remove(TARGET);
        files.put("pzoptimized-files.txt", inventory.getBytes(StandardCharsets.UTF_8));
        recordOnly(files, OLD);
        rejected();
    }

    @Test void editedOrMismatchedBuildInfoAndInventoryRejectAuthority() throws Exception {
        Map<String, byte[]> files = fixture(OLD);
        write(INFO, "revision=1234567890\njar.sha256=".concat(OLD).concat("\npayload.pzBuild=42.22.0\nextra=edited\n").getBytes(StandardCharsets.UTF_8));
        rejected();
        record(files, OLD);
        files.put(INFO, "revision=aaaaaaaaaa\njar.sha256=".concat(OLD).concat("\npayload.pzBuild=42.22.0\n").getBytes(StandardCharsets.UTF_8));
        record(files, OLD);
        rejected();
        files.put(INFO, info(OLD));
        record(files, OLD);
        Files.writeString(root.resolve("pzoptimized-files.txt"), TARGET + "\n");
        rejected();
    }

    @Test void writerOnlyLegacyRecordIsNeverTrusted() throws Exception {
        fixture(OLD);
        String text = Files.readString(root.resolve(StartupPayloadPolicy.RECORD));
        Files.writeString(root.resolve(StartupPayloadPolicy.RECORD), text.replaceAll("(?m)^# (?!writer=).*\\n", ""));
        rejected();
    }

    @Test void linuxDedicatedLayoutWithoutRecordHashesJavaJarAndSoftPasses() throws Exception {
        byte[] jarBytes = Files.readAllBytes(root.resolve("projectzomboid.jar"));
        Files.createDirectories(root.resolve("java"));
        Files.move(root.resolve("projectzomboid.jar"), root.resolve("java/projectzomboid.jar"));
        StartupPayloadPolicy policy = StartupPayloadPolicy.create(root, true, LOG);
        assertEquals("NO_RECORD", policy.diagnostics().get("state"));
        assertEquals("java/projectzomboid.jar", policy.diagnostics().get("gameJarPath"));
        assertEquals(sha(jarBytes), policy.diagnostics().get("actualJarSha256"));
        assertFalse(policy.diagnostics().containsKey("recoveryMessage"));
        assertEquals(0, policy.diagnostics().get("validationFailureCount"));
    }

    @Test void noRecordAndNoResolvableJarIsNotARecoveryCondition() throws Exception {
        Files.delete(root.resolve("projectzomboid.jar"));
        Map<String, String> before = diskHashes();
        StartupPayloadPolicy policy = StartupPayloadPolicy.create(root, true, LOG);
        assertEquals("NO_RECORD", policy.diagnostics().get("state"));
        assertEquals("unavailable", policy.diagnostics().get("actualJarSha256"));
        assertFalse(policy.diagnostics().containsKey("recoveryMessage"));
        assertEquals(before, diskHashes());
    }

    @Test void linuxDedicatedLayoutWithMatchingRecordUsesJavaJar() throws Exception {
        fixture(sha(Files.readAllBytes(root.resolve("projectzomboid.jar"))));
        Files.createDirectories(root.resolve("java"));
        Files.move(root.resolve("projectzomboid.jar"), root.resolve("java/projectzomboid.jar"));
        StartupPayloadPolicy policy = StartupPayloadPolicy.create(root, true, LOG);
        assertEquals("MATCHING", policy.diagnostics().get("state"));
        assertEquals("java/projectzomboid.jar", policy.diagnostics().get("gameJarPath"));
        fixture(OLD);
        StartupPayloadPolicy stale = StartupPayloadPolicy.create(root, true, LOG);
        assertEquals("STALE_GUARDED", stale.diagnostics().get("state"));
        assertArrayEquals(stock, stale.guardedClassBytes("zombie.guard.Target"));
    }

    @Test void windowsRootJarIsPreferredOverJavaDirectory() throws Exception {
        Files.createDirectories(root.resolve("java"));
        Files.write(root.resolve("java/projectzomboid.jar"), "other".getBytes(StandardCharsets.UTF_8));
        assertEquals("projectzomboid.jar", StartupPayloadPolicy.gameJar(root.toAbsolutePath().normalize()));
    }

    @Test void codeSourceJarResolvesClasspathJarInsideRootOnly() throws Exception {
        Path norm = root.toRealPath();
        Files.createDirectories(norm.resolve("java"));
        Path cp = norm.resolve("java/projectzomboid.jar");
        try (ZipOutputStream zip = new ZipOutputStream(Files.newOutputStream(cp))) {
            zip.putNextEntry(new ZipEntry("zombie/GameWindow.class"));
            zip.write(stock);
            zip.closeEntry();
        }
        try (java.net.URLClassLoader loader = new java.net.URLClassLoader(new java.net.URL[]{cp.toUri().toURL()}, null)) {
            assertEquals("java/projectzomboid.jar", StartupPayloadPolicy.codeSourceJar(norm, loader));
            assertEquals("projectzomboid.jar", StartupPayloadPolicy.codeSourceJar(norm.resolve("java"), loader));
            Path elsewhere = Files.createTempDirectory(norm.getParent(), "elsewhere-");
            assertNull(StartupPayloadPolicy.codeSourceJar(elsewhere, loader));
        }
        assertNull(StartupPayloadPolicy.codeSourceJar(norm, null));
    }

    @Test void missingOwnedFileAndMissingOrCorruptJarFailWithoutDiskMutation() throws Exception {
        fixture(OLD);
        Files.delete(root.resolve(TARGET));
        rejected();
        fixture(OLD);
        Files.delete(root.resolve("projectzomboid.jar"));
        rejected();
        Files.writeString(root.resolve("projectzomboid.jar"), "invalid zip");
        rejected();
    }

    @Test void symbolicLinkAndWindowsJunctionRedirectionAreRejected() throws Exception {
        fixture(OLD);
        Path outside = Files.createTempDirectory(root.getParent(), "outside-");
        Files.write(outside.resolve("Target.class"), loose);
        Path original = root.resolve("zombie/guard");
        Files.delete(original.resolve("Target.class"));
        Files.delete(original);
        try {
            Files.createSymbolicLink(original, outside);
        } catch (IOException | UnsupportedOperationException denied) {
            assumeTrue(System.getProperty("os.name").startsWith("Windows"), "symbolic links unavailable");
            Process process = new ProcessBuilder("cmd", "/c", "mklink", "/J", original.toString(), outside.toString())
                    .redirectErrorStream(true).start();
            String result = new String(process.getInputStream().readAllBytes(), StandardCharsets.UTF_8);
            assertEquals(0, process.waitFor(), result);
        }
        Map<String, String> before = diskHashes();
        rejected();
        assertEquals(before, diskHashes());
        assertArrayEquals(loose, Files.readAllBytes(outside.resolve("Target.class")));
    }

    @Test void authoritySymlinkAndOversizedOwnedMetadataAreRejected() throws Exception {
        Map<String, byte[]> files = fixture(OLD);
        files.put(INFO, new byte[256 * 1024 + 1]);
        record(files, OLD);
        rejected();
        fixture(OLD);
        Path record = root.resolve(StartupPayloadPolicy.RECORD);
        Path outside = Files.createTempFile(root.getParent(), "record-", ".txt");
        Files.copy(record, outside, java.nio.file.StandardCopyOption.REPLACE_EXISTING);
        Files.delete(record);
        try { Files.createSymbolicLink(record, outside); }
        catch (IOException | UnsupportedOperationException denied) { return; }
        rejected();
    }

    @Test void linuxDedicatedLayoutReadsRecordBesideJavaJar() throws Exception {
        Path install = root;
        Path java = moveJarToJavaDir();
        root = java;
        try { fixture(sha(Files.readAllBytes(java.resolve("projectzomboid.jar")))); } finally { root = install; }
        Map<String, String> before = diskHashes();
        StartupPayloadPolicy policy = StartupPayloadPolicy.create(install, true, LOG);
        assertEquals("MATCHING", policy.diagnostics().get("state"), policy.diagnostics().toString());
        assertEquals("java", policy.diagnostics().get("payloadRoot"));
        assertEquals("java/projectzomboid.jar", policy.diagnostics().get("gameJarPath"));
        assertEquals("PZOptimized", policy.diagnostics().get("owner"));
        assertNull(policy.guardedClassBytes("zombie.guard.Target"));
        root = java;
        try { fixture(OLD); } finally { root = install; }
        StartupPayloadPolicy stale = StartupPayloadPolicy.create(install, true, LOG);
        assertEquals("STALE_GUARDED", stale.diagnostics().get("state"), stale.diagnostics().toString());
        assertArrayEquals(stock, stale.guardedClassBytes("zombie.guard.Target"));
        assertEquals(before.keySet(), diskHashes().keySet(), "guard must never add or remove game files");
    }

    @Test void linuxUsesJarDirectoryUnlessOnlyLegacyRootHasRecord() throws Exception {
        Path install = root;
        Path java = moveJarToJavaDir();
        StartupPayloadPolicy none = StartupPayloadPolicy.create(install, true, LOG);
        assertEquals("NO_RECORD", none.diagnostics().get("state"));
        assertEquals("java", none.diagnostics().get("payloadRoot"));

        fixture(OLD);
        StartupPayloadPolicy legacy = StartupPayloadPolicy.create(install, true, LOG);
        assertEquals(".", legacy.diagnostics().get("payloadRoot"));
        assertEquals("STALE_GUARDED", legacy.diagnostics().get("state"));

        root = java;
        try { fixture(sha(Files.readAllBytes(java.resolve("projectzomboid.jar")))); }
        finally { root = install; }
        StartupPayloadPolicy canonical = StartupPayloadPolicy.create(install, true, LOG);
        assertEquals("java", canonical.diagnostics().get("payloadRoot"));
        assertEquals("MATCHING", canonical.diagnostics().get("state"));
    }

    private Path moveJarToJavaDir() throws IOException {
        Path java = root.resolve("java");
        Files.createDirectories(java);
        Files.move(root.resolve("projectzomboid.jar"), java.resolve("projectzomboid.jar"));
        return java;
    }

    private Map<String, byte[]> fixture(String expected) throws Exception {
        Map<String, byte[]> files = new LinkedHashMap<>();
        files.put(TARGET, loose);
        files.put(INFO, info(expected));
        record(files, expected);
        return files;
    }
    private static byte[] info(String expected) {
        return ("revision=1234567890\njar.sha256=" + expected + "\npayload.pzBuild=42.22.0\n").getBytes(StandardCharsets.UTF_8);
    }
    private void record(Map<String, byte[]> files, String expected) throws Exception {
        files.remove("pzoptimized-files.txt");
        files.put("pzoptimized-files.txt", (String.join("\n", files.keySet()) + "\n").getBytes(StandardCharsets.UTF_8));
        recordOnly(files, expected);
    }
    private void recordOnly(Map<String, byte[]> files, String expected) throws Exception {
        StringBuilder rows = new StringBuilder();
        for (var file : files.entrySet()) {
            write(file.getKey(), file.getValue());
            rows.append(file.getKey()).append(' ').append(sha(file.getValue())).append('\n');
        }
        Files.writeString(root.resolve(StartupPayloadPolicy.RECORD), "# writer=PZOptimized\n# schemaVersion=2\n"
                + "# game.revision=1234567890\n# game.jar.sha256=" + expected + "\n# game.build=42.22.0\n"
                + "# files.count=" + files.size() + "\n# files.sha256=" + sha(rows.toString().getBytes(StandardCharsets.UTF_8)) + "\n" + rows);
    }
    private void write(String name, byte[] bytes) throws IOException {
        Path file = root.resolve(name);
        Files.createDirectories(file.getParent());
        Files.write(file, bytes);
    }
    private void jar(byte[] bytes) throws IOException {
        try (ZipOutputStream zip = new ZipOutputStream(Files.newOutputStream(root.resolve("projectzomboid.jar")))) {
            zip.putNextEntry(new ZipEntry(TARGET));
            zip.write(bytes);
            zip.closeEntry();
        }
    }
    private void rejected() throws Exception {
        Map<String, String> before = diskHashes();
        StartupPayloadPolicy policy = StartupPayloadPolicy.create(root, true, LOG);
        assertEquals("REJECTED", policy.diagnostics().get("state"), policy.diagnostics().toString());
        assertNull(policy.guardedClassBytes("zombie.guard.Target"));
        assertEquals(0, policy.diagnostics().get("bypassedClassCount"));
        assertEquals(before, diskHashes(), "rejected input must not cause a write");
    }
    private Map<String, String> diskHashes() throws Exception {
        Map<String, String> hashes = new TreeMap<>();
        try (var walk = Files.walk(root)) {
            for (Path file : walk.filter(Files::isRegularFile).toList())
                hashes.put(root.relativize(file).toString(), sha(Files.readAllBytes(file)));
        }
        return hashes;
    }
    private static String sha(byte[] bytes) throws Exception {
        return HexFormat.of().formatHex(MessageDigest.getInstance("SHA-256").digest(bytes));
    }
    private static byte[] clazz(String marker) {
        ClassWriter writer = new ClassWriter(0);
        writer.visit(Opcodes.V25, Opcodes.ACC_PUBLIC, "zombie/guard/Target", null, "java/lang/Object", null);
        writer.visitField(Opcodes.ACC_PUBLIC | Opcodes.ACC_STATIC | Opcodes.ACC_FINAL, "marker", "Ljava/lang/String;", null, marker).visitEnd();
        writer.visitEnd();
        return writer.toByteArray();
    }
}
