package com.fadedmods.fjl.mixin;

import com.fadedmods.fjl.api.FJLEnvironment;
import com.fadedmods.fjl.api.FJLGameBuild;
import com.fadedmods.fjl.api.FJLLogger;
import com.fadedmods.fjl.api.FJLVersion;
import com.fadedmods.fjl.api.PluginEnvironment;
import com.fadedmods.fjl.api.PluginManifest;
import com.fadedmods.fjl.transform.InstalledClassOverrideStage;
import com.fadedmods.fjl.transform.StartupPayloadPolicy;
import org.junit.jupiter.api.Test;
import org.objectweb.asm.ClassWriter;
import org.objectweb.asm.Opcodes;
import org.objectweb.asm.tree.ClassNode;

import java.io.InputStream;
import java.net.URL;
import java.net.URLClassLoader;
import java.nio.charset.StandardCharsets;
import java.nio.file.Files;
import java.nio.file.Path;
import java.security.MessageDigest;
import java.util.HexFormat;
import java.util.LinkedHashMap;
import java.util.List;
import java.util.Map;
import java.util.jar.JarEntry;
import java.util.jar.JarOutputStream;

import static org.junit.jupiter.api.Assertions.*;

/** Exercises one shared startup snapshot against deliberately conflicting loose/resource bytes. */
class StartupPayloadMixinParityTest {
    private static final String TARGET = "zombie/payloadguard/MixinTarget";

    @Test
    void explicitLinuxPreflightUsesTheSameNestedOverrideAsRuntime() throws Exception {
        Path build = Path.of("build").toAbsolutePath();
        Files.createDirectories(build);
        Path root = Files.createTempDirectory(build, "payload-mixin-linux-");
        Path classes = Files.createDirectory(root.resolve("java"));
        byte[] stock = target("stockOnly");
        byte[] loose = target("looseOnly");
        writeJar(classes.resolve("projectzomboid.jar"), Map.of(TARGET + ".class", stock));
        Path selected = classes.resolve(TARGET + ".class");
        Files.createDirectories(selected.getParent());
        Files.write(selected, loose);
        StartupPayloadPolicy policy = StartupPayloadPolicy.create(root, true, new SilentLogger());
        try (InputStream input = InstalledClassOverrideLookup.openSelectedOverride(TARGET, policy)) {
            assertNotNull(input);
            assertArrayEquals(loose, input.readAllBytes());
        }
        assertArrayEquals(loose, new InstalledClassOverrideStage(new SilentLogger(), root, policy)
                .transform(null, TARGET, null, null, stock));
    }

    @Test
    void guardedStockWinsForPreflightClassNodesResourcesAndDefinition() throws Exception {
        Path build = Path.of("build").toAbsolutePath();
        Files.createDirectories(build);
        Path root = Files.createTempDirectory(build, "payload-mixin-parity-");
        byte[] stock = target("stockOnly");
        byte[] stale = target("staleOnly");
        String unowned = "zombie/payloadguard/Unowned";
        byte[] unownedLoose = target(unowned, "otherModOverride");
        writeJar(root.resolve("projectzomboid.jar"), Map.of(TARGET + ".class", stock,
                unowned + ".class", target(unowned, "otherModStock")));
        installOwnedFixture(root, stale);
        Files.write(root.resolve(unowned + ".class"), unownedLoose);
        FJLLogger logger = new SilentLogger();
        StartupPayloadPolicy policy = StartupPayloadPolicy.create(root, true, logger);
        assertArrayEquals(stock, policy.guardedClassBytes(TARGET), policy.diagnostics().toString());

        String previousRoot = System.getProperty("fjl.game.root");
        ClassLoader previousLoader = FJLMixinRuntime.getGameClassLoader();
        try (URLClassLoader looseFirst = new URLClassLoader(new URL[]{root.toUri().toURL(),
                root.resolve("projectzomboid.jar").toUri().toURL()}, getClass().getClassLoader()) {
            @Override protected Class<?> loadClass(String name, boolean resolve) throws ClassNotFoundException {
                if (name.startsWith("zombie.payloadguard.")) {
                    throw new AssertionError("Metadata inspection must not load " + name);
                }
                return super.loadClass(name, resolve);
            }
        }) {
            System.setProperty("fjl.game.root", root.toString());
            FJLMixinRuntime.configure(null, logger, FJLEnvironment.CLIENT);
            FJLMixinRuntime.observeClassLoader(looseFirst);
            FJLMixinBootstrap.configurePayloadPolicy(policy);
            try (InputStream incoming = looseFirst.getResourceAsStream(TARGET + ".class")) {
                assertNotNull(incoming);
                assertArrayEquals(stale, incoming.readAllBytes(), "Fixture must resolve loose bytes first");
            }

            FJLMixinService service = new FJLMixinService();
            for (String name : List.of(TARGET, TARGET.replace('/', '.'), TARGET.replace('/', '\\'))) {
                for (boolean runTransformers : List.of(false, true)) {
                    ClassNode node = service.getClassNode(name, runTransformers);
                    assertTrue(node.methods.stream().anyMatch(method -> method.name.equals("stockOnly")));
                    assertFalse(node.methods.stream().anyMatch(method -> method.name.equals("staleOnly")));
                }
            }
            try (InputStream resource = service.getResourceAsStream("/" + TARGET + ".class")) {
                assertNotNull(resource);
                assertArrayEquals(stock, resource.readAllBytes());
            }
            try (URLClassLoader jarFirst = new URLClassLoader(new URL[]{
                    root.resolve("projectzomboid.jar").toUri().toURL(), root.toUri().toURL()}, getClass().getClassLoader())) {
                FJLMixinRuntime.observeClassLoader(jarFirst);
                try (InputStream resource = service.getResourceAsStream(unowned + ".class")) {
                    assertNotNull(resource);
                    assertArrayEquals(unownedLoose, resource.readAllBytes(),
                            "Ordinary overrides retain selection when the jar precedes the game directory");
                }
                try (InputStream resource = service.getResourceAsStream(TARGET + ".class")) {
                    assertNotNull(resource);
                    assertArrayEquals(stock, resource.readAllBytes());
                }
                FJLMixinRuntime.observeClassLoader(looseFirst);
            }

            Path plugin = root.resolve("parity-plugin.jar");
            Map<String, byte[]> entries = new LinkedHashMap<>();
            entries.put("parity.mixins.json", config("StockMixin", true));
            entries.put("stale.mixins.json", config("StaleMixin", false));
            entries.put("missing.mixins.json", config("MissingMixin", false));
            entries.put("fixture/mixin/StockMixin.class", mixin("StockMixin", TARGET, "stockOnly()V"));
            entries.put("fixture/mixin/StaleMixin.class", mixin("StaleMixin", TARGET, "staleOnly()V"));
            entries.put("fixture/mixin/MissingMixin.class", mixin("MissingMixin", "missing/NoSuchTarget", "run()V"));
            writeJar(plugin, entries);
            FJLMixinBootstrap.Preflight preflight = FJLMixinBootstrap.preflightPlugin(plugin, manifest(),
                    FJLEnvironment.CLIENT, FJLGameBuild.parse("unknown"), logger, looseFirst);
            assertEquals(List.of("parity.mixins.json"), preflight.configResources());
            assertEquals(2, preflight.skippedConfigs().size());
            assertTrue(preflight.skippedConfigs().stream().anyMatch(reason -> reason.contains("staleOnly")));
            assertTrue(preflight.skippedConfigs().stream().anyMatch(reason -> reason.contains("Target class not found")));

            InstalledClassOverrideStage stage = new InstalledClassOverrideStage(logger, root, policy);
            assertArrayEquals(stock, stage.transform(looseFirst, TARGET, null, null, stale));
            assertArrayEquals(stale, Files.readAllBytes(root.resolve(TARGET + ".class")),
                    "Guarded reads must preserve the installed loose file");
            verifyOfflinePoliciesAreScoped(root, logger, service);
            assertThrows(IllegalStateException.class, () -> FJLMixinBootstrap.configurePayloadPolicy(
                    StartupPayloadPolicy.create(root, false, logger)), "Startup selection cannot change after configuration");
        } finally {
            FJLMixinRuntime.observeClassLoader(previousLoader);
            if (previousRoot == null) System.clearProperty("fjl.game.root");
            else System.setProperty("fjl.game.root", previousRoot);
        }
    }

    private void verifyOfflinePoliciesAreScoped(Path runtimeRoot, FJLLogger logger,
                                                FJLMixinService runtimeService) throws Exception {
        for (boolean matching : List.of(false, true)) {
            Path offlineRoot = Files.createTempDirectory(runtimeRoot.getParent(), "offline-policy-");
            writeJar(offlineRoot.resolve("projectzomboid.jar"), Map.of(TARGET + ".class", target("offlineStock")));
            String expectedHash = matching
                    ? hash(Files.readAllBytes(offlineRoot.resolve("projectzomboid.jar"))) : "0".repeat(64);
            installOwnedFixture(offlineRoot, target("offlineOptimized"), expectedHash);
            StartupPayloadPolicy offlinePolicy = StartupPayloadPolicy.create(offlineRoot, true, logger);
            String expectedMethod = matching ? "offlineOptimized" : "offlineStock";
            Path plugin = offlineRoot.resolve("plugin.jar");
            writeJar(plugin, Map.of("parity.mixins.json", config("OfflineMixin", true),
                    "fixture/mixin/OfflineMixin.class", mixin("OfflineMixin", TARGET, expectedMethod + "()V")));
            try (URLClassLoader offlineLoader = new URLClassLoader(new URL[]{offlineRoot.toUri().toURL(),
                    offlineRoot.resolve("projectzomboid.jar").toUri().toURL()}, getClass().getClassLoader())) {
                System.setProperty("fjl.game.root", offlineRoot.toString());
                FJLMixinBootstrap.Preflight preflight = FJLMixinBootstrap.preflightPlugin(plugin,
                        manifest(List.of("parity.mixins.json")), FJLEnvironment.CLIENT,
                        FJLGameBuild.parse("unknown"), logger, offlineLoader, offlinePolicy);
                assertEquals(List.of("parity.mixins.json"), preflight.configResources(),
                        "Each offline preflight must use its supplied root's policy");
                assertTrue(runtimeService.getClassNode(TARGET).methods.stream()
                        .anyMatch(method -> method.name.equals("stockOnly")),
                        "Offline preflight must not replace the startup runtime snapshot");
            } finally {
                System.setProperty("fjl.game.root", runtimeRoot.toString());
            }
        }
    }

    private static void installOwnedFixture(Path root, byte[] looseClass) throws Exception {
        installOwnedFixture(root, looseClass, "0".repeat(64));
    }

    private static void installOwnedFixture(Path root, byte[] looseClass, String expectedHash) throws Exception {
        String metadata = "com/fadedmods/pzoptimized/optimization/build-info.properties";
        Map<String, byte[]> files = new LinkedHashMap<>();
        files.put(metadata, ("revision=4a0e9546ec\njar.sha256=" + expectedHash
                + "\npayload.pzBuild=42.21.0\n").getBytes(StandardCharsets.UTF_8));
        files.put(TARGET + ".class", looseClass);
        files.put("pzoptimized-files.txt", (String.join("\n", files.keySet()) + "\n")
                .getBytes(StandardCharsets.UTF_8));
        StringBuilder rows = new StringBuilder();
        for (var file : files.entrySet()) {
            Path destination = root.resolve(file.getKey());
            Files.createDirectories(destination.getParent());
            Files.write(destination, file.getValue());
            rows.append(file.getKey()).append(' ').append(hash(file.getValue())).append('\n');
        }
        Files.writeString(root.resolve("pzoptimized-installed.txt"), "# writer=PZOptimized\n"
                + "# schemaVersion=2\n# game.revision=4a0e9546ec\n# game.jar.sha256=" + expectedHash
                + "\n# game.build=42.21.0\n# files.count=" + files.size()
                + "\n# files.sha256=" + hash(rows.toString().getBytes(StandardCharsets.UTF_8)) + "\n" + rows);
    }

    private static byte[] target(String methodName) {
        return target(TARGET, methodName);
    }

    private static byte[] target(String name, String methodName) {
        ClassWriter writer = new ClassWriter(0);
        writer.visit(Opcodes.V25, Opcodes.ACC_PUBLIC, name, null, "java/lang/Object", null);
        var method = writer.visitMethod(Opcodes.ACC_PUBLIC | Opcodes.ACC_STATIC, methodName, "()V", null, null);
        method.visitCode();
        method.visitInsn(Opcodes.RETURN);
        method.visitMaxs(0, 0);
        method.visitEnd();
        writer.visitEnd();
        return writer.toByteArray();
    }

    private static byte[] mixin(String name, String target, String selector) {
        ClassWriter writer = new ClassWriter(0);
        writer.visit(Opcodes.V25, Opcodes.ACC_PUBLIC | Opcodes.ACC_ABSTRACT,
                "fixture/mixin/" + name, null, "java/lang/Object", null);
        var mixin = writer.visitAnnotation("Lorg/spongepowered/asm/mixin/Mixin;", false);
        var targets = mixin.visitArray("targets");
        targets.visit(null, target.replace('/', '.'));
        targets.visitEnd();
        mixin.visitEnd();
        var method = writer.visitMethod(Opcodes.ACC_PRIVATE | Opcodes.ACC_STATIC, "inject",
                "(Lorg/spongepowered/asm/mixin/injection/callback/CallbackInfo;)V", null, null);
        var inject = method.visitAnnotation("Lorg/spongepowered/asm/mixin/injection/Inject;", true);
        var methods = inject.visitArray("method");
        methods.visit(null, selector);
        methods.visitEnd();
        inject.visitEnd();
        method.visitCode();
        method.visitInsn(Opcodes.RETURN);
        method.visitMaxs(0, 1);
        method.visitEnd();
        writer.visitEnd();
        return writer.toByteArray();
    }

    private static byte[] config(String mixin, boolean required) {
        return ("{\"required\":" + required + ",\"minVersion\":\"0.8.7\",\"target\":\"@env(PREINIT)\","
                + "\"compatibilityLevel\":\"JAVA_25\",\"package\":\"fixture.mixin\",\"mixins\":[\"" + mixin + "\"]}")
                .getBytes(StandardCharsets.UTF_8);
    }

    private static PluginManifest manifest() {
        return manifest(List.of("parity.mixins.json", "stale.mixins.json", "missing.mixins.json"));
    }

    private static PluginManifest manifest(List<String> configs) {
        return new PluginManifest(1, "faded.test.payloadparity", "Payload parity", FJLVersion.parse("1.0.0"),
                "", List.of("Faded"), PluginEnvironment.BOTH, FJLVersion.parse("0.2.0"), List.of("*"),
                Map.of(), Map.of("common", configs),
                Map.of(), Map.of(), List.of(), true, true);
    }

    private static String hash(byte[] bytes) throws Exception {
        return HexFormat.of().formatHex(MessageDigest.getInstance("SHA-256").digest(bytes));
    }

    private static void writeJar(Path jar, Map<String, byte[]> entries) throws Exception {
        try (JarOutputStream output = new JarOutputStream(Files.newOutputStream(jar))) {
            for (var entry : entries.entrySet()) {
                output.putNextEntry(new JarEntry(entry.getKey()));
                output.write(entry.getValue());
                output.closeEntry();
            }
        }
    }

    private static final class SilentLogger implements FJLLogger {
        @Override public void trace(String message) { }
        @Override public void debug(String message) { }
        @Override public void info(String message) { }
        @Override public void warn(String message) { }
        @Override public void error(String message) { }
        @Override public void error(String message, Throwable cause) { }
        @Override public void warn(String message, Throwable cause) { }
        @Override public FJLLogger getChild(String name) { return this; }
    }
}
