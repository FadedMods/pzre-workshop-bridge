package com.fadedmods.fjl.core.enabled;

import com.fadedmods.fjl.api.FJLEnvironment;
import com.fadedmods.fjl.core.discovery.PluginDiscovery;
import com.fadedmods.fjl.core.log.FJLLoggerImpl;
import org.junit.jupiter.api.Test;
import org.junit.jupiter.api.io.TempDir;

import java.nio.charset.StandardCharsets;
import java.nio.file.Files;
import java.nio.file.Path;
import java.util.List;
import java.util.jar.JarEntry;
import java.util.jar.JarOutputStream;

import static org.junit.jupiter.api.Assertions.*;

class DiscoveryRefusalAdmissionTest {
    @TempDir Path home;

    @Test
    void malformedActiveJarBlocksSaveButInactiveBrokenModDoesNot() throws Exception {
        Path jar = modJar("DifferentFolder", "ActualEnabledID");
        Files.writeString(jar, "broken jar");
        var discovery = new PluginDiscovery(FJLLoggerImpl.bootstrap(false), "42.20.2");
        var session = session(discovery);
        assertTrue(session.check("LuaOnly", "menu").compatible());
        var rejected = session.check("\\ActualEnabledID", "save|Sandbox|ExistingSave");
        assertFalse(rejected.compatible());
        assertFalse(rejected.restartPossible(), "repair is needed; restarting cannot fix malformed bytes");
        assertTrue(rejected.message().contains("ActualEnabledID"));
        assertEquals(1, discovery.getRefusals().size());
        writePlugin(jar, "broken.plugin", "fixed", false);
        var repaired = session.check("ActualEnabledID", "menu");
        assertFalse(repaired.compatible());
        assertTrue(repaired.restartPossible(), "fixed Java can be activated on a new JVM");
        assertTrue(discovery.getRefusals().isEmpty(), "new discovery must clear obsolete refusals");
    }

    @Test
    void duplicateCandidatesRetainEveryOwnerAndRespectExplicitDisable() throws Exception {
        Path first = modJar("FolderA", "OwnerA");
        Path second = modJar("FolderB", "OwnerB");
        writePlugin(first, "duplicate.plugin", "first", false);
        writePlugin(second, "duplicate.plugin", "second", false);
        var discovery = new PluginDiscovery(FJLLoggerImpl.bootstrap(false), "42.20.2");
        var session = session(discovery);
        assertFalse(session.check("OwnerA", "menu").compatible());
        assertFalse(session.check("OwnerB", "menu").compatible());
        assertTrue(session.check("UnrelatedMod", "menu").compatible());
        assertEquals(2, discovery.getRefusals().size());
        Path profile = home.resolve("FadedJavaLoader/profiles/default.json");
        Files.createDirectories(profile.getParent());
        Files.writeString(profile, """
                {"schemaVersion":2,"pluginSource":"modList","disabledPlugins":["duplicate.plugin"]}
                """);
        assertTrue(session.check("OwnerA", "menu").compatible());
    }

    @Test
    void protectedPackageRefusalIgnoresOldInstallerInventoryForInactiveMod() throws Exception {
        Path jar = modJar("ModFolder", "ActiveOwner");
        writePlugin(jar, "protected.plugin", "protected", true);
        Path profile = home.resolve("FadedJavaLoader/profiles/default.json");
        Files.createDirectories(profile.getParent());
        Files.writeString(profile, """
                {"schemaVersion":2,"pluginSource":"modList","enabledPlugins":["protected.plugin"]}
                """);
        var session = session(new PluginDiscovery(FJLLoggerImpl.bootstrap(false), "42.20.2"));
        assertTrue(session.check("LuaOnly", "menu").compatible());
        var refused = session.check("ActiveOwner", "menu");
        assertFalse(refused.compatible());
        assertTrue(refused.message().contains("protected packages"));
        assertFalse(refused.restartPossible());
    }

    @Test
    void invalidZombieBuddyJarUsesSelectedVersionOwner() throws Exception {
        Path root = home.resolve("mods/VersionedMod");
        Files.createDirectories(root.resolve("42.20"));
        Files.createDirectories(root.resolve("42"));
        Files.writeString(root.resolve("42/mod.info"), "id=OldOwner\n");
        Files.writeString(root.resolve("42.20/mod.info"), "id=CurrentOwner\njavaPkgName=example.versioned\njavaJarFile=media/java/missing.jar\n");
        var session = session(new PluginDiscovery(FJLLoggerImpl.bootstrap(false), "42.20.2"));
        assertTrue(session.check("OldOwner", "menu").compatible());
        var refused = session.check("CurrentOwner", "menu");
        assertFalse(refused.compatible());
        assertFalse(refused.restartPossible());
        assertTrue(refused.message().contains("CurrentOwner"));
    }

    @Test
    void validZombieBuddyDeclarationCanOwnJarInNativeDiscoveryDirectory() throws Exception {
        Path jar = modJar("ZombieBuddyMod", "ZombieBuddyOwner");
        Files.writeString(jar.getParent().getParent().resolve("mod.info"),
                "id=ZombieBuddyOwner\njavaPkgName=example.zbplugin\njavaJarFile=java/plugin.jar\n");
        try (JarOutputStream output = new JarOutputStream(Files.newOutputStream(jar))) {
            output.putNextEntry(new JarEntry("marker.txt"));
            output.write("not an FJL-format plugin".getBytes(StandardCharsets.UTF_8));
            output.closeEntry();
        }
        var discovery = new PluginDiscovery(FJLLoggerImpl.bootstrap(false), "42.20.2");
        var session = session(discovery);
        var check = session.check("ZombieBuddyOwner", "menu");
        assertTrue(discovery.getRefusals().isEmpty(), "valid ZB metadata supersedes the absent native FJL manifest");
        assertTrue(check.restartPossible(), check.message());
    }

    private PluginSelectionSession session(PluginDiscovery discovery) {
        var resolver = new EnabledModResolver(FJLLoggerImpl.bootstrap(false), home.resolve("FadedJavaLoader/profiles"),
                home, "default", null, FJLEnvironment.CLIENT);
        var session = new PluginSelectionSession();
        session.configure(resolver, () -> discovery.discover(home.resolve("mods"), null, List.of()),
                List.of(), home, FJLEnvironment.CLIENT, discovery::getRefusals);
        return session;
    }

    private Path modJar(String folder, String id) throws Exception {
        Path root = home.resolve("mods").resolve(folder).resolve("42");
        Files.createDirectories(root.resolve("java"));
        Files.writeString(root.resolve("mod.info"), "id=" + id + "\n");
        return root.resolve("java/plugin.jar");
    }

    private static void writePlugin(Path jar, String id, String marker, boolean protectedPackage) throws Exception {
        String manifest = """
                {"schemaVersion":1,"id":"%s","name":"Test","version":"1.0.0",
                 "description":"test","authors":["test"],"environment":"BOTH",
                 "minimumLoaderVersion":"0.3.0","supportedPZBuilds":["42.20.*"],
                 "entrypoints":{"common":["example.Plugin"]},"transforming":false,"required":true}
                """.formatted(id);
        try (JarOutputStream output = new JarOutputStream(Files.newOutputStream(jar))) {
            output.putNextEntry(new JarEntry("META-INF/faded-java-mod.json"));
            output.write(manifest.getBytes(StandardCharsets.UTF_8));
            output.closeEntry();
            output.putNextEntry(new JarEntry(protectedPackage ? "zombie/Unsafe.class" : "marker.txt"));
            output.write(marker.getBytes(StandardCharsets.UTF_8));
            output.closeEntry();
        }
    }
}
