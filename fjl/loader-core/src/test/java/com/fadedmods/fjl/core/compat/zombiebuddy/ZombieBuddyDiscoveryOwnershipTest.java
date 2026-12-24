package com.fadedmods.fjl.core.compat.zombiebuddy;

import com.fadedmods.fjl.api.FJLEnvironment;
import com.fadedmods.fjl.core.discovery.DiscoveredPlugin;
import com.fadedmods.fjl.core.discovery.PluginDiscovery;
import com.fadedmods.fjl.core.enabled.EnabledModResolver;
import com.fadedmods.fjl.core.log.FJLLoggerImpl;
import com.fadedmods.fjl.core.util.PluginIdValidator;
import org.junit.jupiter.api.Test;
import org.junit.jupiter.api.io.TempDir;
import org.objectweb.asm.ClassWriter;
import org.objectweb.asm.Opcodes;

import java.io.IOException;
import java.lang.instrument.Instrumentation;
import java.lang.reflect.Proxy;
import java.nio.file.Files;
import java.nio.file.Path;
import java.util.List;
import java.util.Map;
import java.util.Set;
import java.util.jar.JarEntry;
import java.util.jar.JarOutputStream;

import static org.junit.jupiter.api.Assertions.*;

class ZombieBuddyDiscoveryOwnershipTest {
    @TempDir Path temporary;

    @Test void installedForksKeepIndependentOwnersUntilSelection() throws Exception {
        Path mods = temporary.resolve("mods");
        Path original = fixture(mods.resolve("original"), "pz3d", "original");
        fixture(mods.resolve("fork"), "PZ3DTextureChanger", "fork");
        PluginDiscovery discovery = discovery();
        List<DiscoveredPlugin> candidates = discovery.discover(mods, null, List.of());
        assertEquals(2, candidates.size());
        assertTrue(discovery.getRefusals().isEmpty());
        assertEquals(2, candidates.stream().map(DiscoveredPlugin::getId).distinct().count());
        assertTrue(candidates.stream().allMatch(p -> PluginIdValidator.isValid(p.getId())));
        DiscoveredPlugin base = candidates.stream().filter(p -> p.getZombieBuddyMetadata().modId().equals("pz3d")).findFirst().orElseThrow();
        assertEquals(ZombieBuddyDiscovery.discover(original, "direct").getId(), base.getId(),
                "identity must not depend on installed alternatives or scan order");

        var resolver = new EnabledModResolver(FJLLoggerImpl.bootstrap(false), temporary.resolve("profiles"),
                temporary, "default", null, FJLEnvironment.CLIENT);
        var decisions = resolver.resolveForMods(candidates, Set.of("PZ3DTextureChanger"));
        List<DiscoveredPlugin> selected = candidates.stream().filter(p -> decisions.get(p.getId()).enabled()).toList();
        assertEquals(1, selected.size());
        assertEquals("PZ3DTextureChanger", selected.getFirst().getZombieBuddyMetadata().modId());
        assertTrue(runtime().preparationRefusals(selected).isEmpty());
        assertEquals(2, runtime().preparationRefusals(candidates).size(),
                "selecting both owners of the same Java classes must still refuse both");
    }

    @Test void onlyIdenticalCopiesOfTheSameOwnerCoalesce() throws Exception {
        Path mods = temporary.resolve("mods");
        Path first = fixture(mods.resolve("a"), "Example", "same");
        Path second = fixture(mods.resolve("b"), "Example", "different");
        Files.copy(first.resolve("42/media/java/mod.jar"), second.resolve("42/media/java/mod.jar"),
                java.nio.file.StandardCopyOption.REPLACE_EXISTING);
        PluginDiscovery discovery = discovery();
        var candidates = discovery.discover(mods, null, List.of());
        assertEquals(1, candidates.size());
        assertEquals(2, candidates.getFirst().getEquivalentJarPaths().size());
        assertTrue(discovery.getRefusals().isEmpty());

        Files.writeString(second.resolve("42/mod.info"), info("OtherOwner"));
        candidates = discovery.discover(mods, null, List.of());
        assertEquals(2, candidates.size(), "identical bytes do not erase separate mod ownership");
        assertTrue(candidates.stream().allMatch(p -> p.getEquivalentJarPaths().size() == 1));
    }

    @Test void conflictingCopiesOfTheSameOwnerRemainRefused() throws Exception {
        Path mods = temporary.resolve("mods");
        fixture(mods.resolve("a"), "Example", "one");
        fixture(mods.resolve("b"), "Example", "two");
        fixture(mods.resolve("c"), "Example", "three");
        PluginDiscovery discovery = discovery();
        assertTrue(discovery.discover(mods, null, List.of()).isEmpty());
        assertEquals(3, discovery.getRefusals().size());
    }

    @Test void preservesMergedDependenciesAndSeparateGameAndApiBounds() throws Exception {
        Path root = fixture(temporary.resolve("merged"), "Example", "test");
        Files.createDirectories(root.resolve("common"));
        Files.writeString(root.resolve("mod.info"), "id=RootOwner\nrequire=RootDependency\nloadAfter=RootOrder\nversionMax=42.99\n");
        Files.writeString(root.resolve("common/mod.info"), "id=CommonOwner\nrequire=\\ZombieBuddy,\\pz3d\nloadAfter=\\BaseAssets\nZBVersionMin=2.3.2\n");
        Files.writeString(root.resolve("42/mod.info"), info("VersionOwner")
                + "versionMin=42.21.0\nZBVersionMax=2.4.0\njavaPreload=true\n");
        var metadata = ZombieBuddyDiscovery.discover(root, "test", "42.21.0").getZombieBuddyMetadata();
        assertEquals("VersionOwner", metadata.modId());
        assertEquals(List.of("ZombieBuddy", "pz3d"), metadata.requiredModIds());
        assertEquals(List.of("BaseAssets"), metadata.loadAfterModIds());
        assertEquals("42.21.0", metadata.gameVersionMin());
        assertEquals("42.99", metadata.gameVersionMax());
        assertEquals("2.3.2", metadata.versionMin());
        assertEquals("2.4.0", metadata.versionMax());
        assertTrue(metadata.preload());
        assertEquals("\\ZombieBuddy,\\pz3d", metadata.originalProperties().get("require"));
        assertThrows(UnsupportedOperationException.class, () -> metadata.originalProperties().put("require", ""));
    }

    @Test void correctsOnlyTheAuditedMovementFixWithoutErasingOriginalDependencies() throws Exception {
        Map<String, String> values = Map.of("require", "require=\\ZombieBuddy,\\pz3d");
        String hash = "0704D48880C745612636808A9E40497C444518338B970BCAFE833B5336B37F52";
        var metadata = ZombieBuddyDiscovery.metadataFor("PZ3D-PATCHES", "com.max.pz3dfix", temporary.resolve("mod.info"), values, hash);
        assertEquals(List.of("ZombieBuddy", "pz3d"), metadata.requiredModIds());
        assertEquals(values, metadata.originalProperties());
        assertEquals(1, metadata.diagnostics().size());
        assertTrue(metadata.diagnostics().getFirst().contains(hash));
        assertThrows(IOException.class, () -> ZombieBuddyDiscovery.metadataFor("PZ3D-PATCHES", "com.max.pz3dfix", temporary, values, "different"));
        assertThrows(IOException.class, () -> ZombieBuddyDiscovery.metadataFor("AnotherMod", "com.max.pz3dfix", temporary, values, hash));
        assertThrows(IOException.class, () -> ZombieBuddyDiscovery.metadataFor("PZ3D-PATCHES", "com.other", temporary, values, hash));
    }

    @Test void selectsZeroMinorDirectoryWhenOnly42PointZeroExists() throws Exception {
        Path root = temporary.resolve("versioned");
        Files.createDirectories(root.resolve("42.0"));
        assertEquals(root.resolve("42.0"), ZombieBuddyDiscovery.selectVersionDirectory(root, "42.21.0"));
    }

    @Test void checksGameBoundsIndependentlyFromTheBuddyApiVersion() throws Exception {
        var metadata = ZombieBuddyDiscovery.metadataFor("Example", "example", temporary,
                Map.of("versionmin", "42.21.0", "versionmax", "42.22", "zbversionmin", "2.3.2"), "hash");
        assertFalse(metadata.supportsGameVersion("42.20.4"));
        assertTrue(metadata.gameVersionRefusal("42.20.4").contains("requires game version >= 42.21.0"));
        assertTrue(metadata.supportsGameVersion("42.21"));
        assertTrue(metadata.supportsGameVersion("42.21.1"));
        assertTrue(metadata.supportsGameVersion("42.22.0"));
        assertFalse(metadata.supportsGameVersion("42.22.1"));
        assertFalse(metadata.supportsGameVersion("42"), "unknown minor build cannot satisfy explicit bounds");
        assertFalse(metadata.supportsGameVersion(null));
        var invalid = ZombieBuddyDiscovery.metadataFor("Example", "example", temporary,
                Map.of("versionmin", "42.*"), "hash");
        assertFalse(invalid.supportsGameVersion("42.21.0"));
        assertTrue(invalid.gameVersionRefusal("42.21.0").contains("Invalid game version bounds"));
    }

    private PluginDiscovery discovery() { return new PluginDiscovery(FJLLoggerImpl.bootstrap(false), "42.21.0"); }

    private Path fixture(Path root, String owner, String variant) throws Exception {
        Path jar = root.resolve("42/media/java/mod.jar");
        Files.createDirectories(jar.getParent());
        Files.writeString(root.resolve("42/mod.info"), info(owner));
        ClassWriter writer = new ClassWriter(0);
        writer.visit(Opcodes.V17, Opcodes.ACC_PUBLIC, "ownershipfixture/shared/Main", null, "java/lang/Object", null);
        var method = writer.visitMethod(Opcodes.ACC_PUBLIC | Opcodes.ACC_STATIC, "main", "([Ljava/lang/String;)V", null, null);
        method.visitCode(); method.visitLdcInsn(variant); method.visitInsn(Opcodes.POP);
        method.visitInsn(Opcodes.RETURN); method.visitMaxs(1, 1); method.visitEnd(); writer.visitEnd();
        try (JarOutputStream output = new JarOutputStream(Files.newOutputStream(jar))) {
            output.putNextEntry(new JarEntry("ownershipfixture/shared/Main.class"));
            output.write(writer.toByteArray()); output.closeEntry();
        }
        return root;
    }

    private String info(String owner) {
        return "id=" + owner + "\njavaPkgName=ownershipfixture.shared\njavaJarFile=media/java/mod.jar\n";
    }

    private ZombieBuddyRuntime runtime() {
        Instrumentation instrumentation = (Instrumentation) Proxy.newProxyInstance(getClass().getClassLoader(),
                new Class<?>[]{Instrumentation.class}, (proxy, method, args) -> {
                    if (method.getName().equals("getAllLoadedClasses")) return new Class<?>[0];
                    if (method.getName().equals("appendToSystemClassLoaderSearch")) {
                        ((java.util.jar.JarFile) args[0]).close();
                    }
                    if (method.getReturnType() == boolean.class) return true;
                    return null;
                });
        return new ZombieBuddyRuntime(instrumentation, FJLLoggerImpl.bootstrap(false), temporary.resolve("loader"));
    }
}
