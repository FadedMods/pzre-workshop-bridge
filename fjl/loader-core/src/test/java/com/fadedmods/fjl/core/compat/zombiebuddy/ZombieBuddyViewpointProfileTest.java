package com.fadedmods.fjl.core.compat.zombiebuddy;

import com.fadedmods.fjl.core.discovery.DiscoveredPlugin;
import net.bytebuddy.dynamic.loading.ByteArrayClassLoader;
import org.junit.jupiter.api.Test;

import java.io.File;
import java.nio.file.Files;
import java.nio.file.Path;
import java.util.Map;

import static org.junit.jupiter.api.Assertions.*;
import static org.junit.jupiter.api.Assumptions.assumeTrue;

/** The audited Viewpoint build gate must verify the staged stock game JAR. */
class ZombieBuddyViewpointProfileTest {

    @Test
    void buildPinVerifiesTheStagedStockJar() throws Exception {
        String root = System.getenv("FJL_TEST_WORKSHOP_ROOT");
        assumeTrue(root != null && !root.isBlank(), "FJL_TEST_WORKSHOP_ROOT not set");
        Path mod = Path.of(root).resolve("3809306528/mods/Viewpoint");
        assumeTrue(Files.isDirectory(mod), "Viewpoint not installed: " + mod);
        DiscoveredPlugin plugin = ZombieBuddyDiscovery.discover(mod, "viewpoint-test", "42.23.0");
        Path apiJar = Path.of(System.getenv().getOrDefault("FJL_TEST_ZB_API",
                "../../.work/a56-test/workshop-bridge/runtime/zb-api.jar")).toAbsolutePath().normalize();
        assertTrue(Files.isRegularFile(apiJar), "ZB API jar not staged: " + apiJar);
        ClassLoader resources = new java.net.URLClassLoader(
                new java.net.URL[]{apiJar.toUri().toURL()}, getClass().getClassLoader());
        ClassLoader previousLoader = Thread.currentThread().getContextClassLoader();
        Thread.currentThread().setContextClassLoader(resources);
        ZombieBuddyJar jar;
        try {
            jar = ZombieBuddyJar.read(plugin, resources);
        } finally {
            Thread.currentThread().setContextClassLoader(previousLoader);
        }
        assertTrue(jar.compatibilityNotes.stream().anyMatch(note -> note.contains("staged stock")),
                () -> "missing viewpoint profile note: " + jar.compatibilityNotes);
        byte[] converted = jar.classes.get("viewpoint.platform.BuildPin");
        assertNotNull(converted, "BuildPin was not converted");

        Path staged = Files.createTempDirectory("viewpoint-game-root");
        Path stockJar = staged.resolve("projectzomboid.jar");
        Files.write(stockJar, new byte[]{1, 2, 3});
        String previous = System.getProperty("fjl.game.root");
        System.setProperty("fjl.game.root", staged.toString());
        Map<String, byte[]> definitions = new java.util.HashMap<>();
        jar.classes.forEach((name, bytes) -> {
            if (name.startsWith("viewpoint.platform.BuildPin")) definitions.put(name, bytes);
        });
        ByteArrayClassLoader loader = new ByteArrayClassLoader.ChildFirst(
                getClass().getClassLoader(), definitions,
                ByteArrayClassLoader.PersistenceHandler.MANIFEST);
        try {
            Class<?> pin = loader.loadClass("viewpoint.platform.BuildPin");
            Object located = pin.getDeclaredMethod("gameJar").invoke(null);
            assertEquals(stockJar.toFile(), located,
                    "build gate must verify the staged stock JAR, not the serving JAR");
        } finally {
            if (previous == null) System.clearProperty("fjl.game.root");
            else System.setProperty("fjl.game.root", previous);
        }
        assertTrue(new File(staged.toFile(), "projectzomboid.jar").isFile());
    }
}
