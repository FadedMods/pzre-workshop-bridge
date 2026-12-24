package com.fadedmods.fjl.core.bridge;

import org.junit.jupiter.api.Test;

import java.net.URL;
import java.net.URLClassLoader;
import java.nio.file.Files;
import java.nio.file.Path;

import static org.junit.jupiter.api.Assertions.assertEquals;
import static org.junit.jupiter.api.Assertions.assertNotNull;
import static org.junit.jupiter.api.Assumptions.assumeTrue;

class RuntimeLuaBridgeCompilerTest {
    @Test
    void compilesBundledCallbacksWithTheInstalledGameCompiler() throws Exception {
        String gameDirectory = System.getenv("PZ_GAME_DIR");
        assumeTrue(gameDirectory != null && !gameDirectory.isBlank(), "PZ_GAME_DIR required");
        Path gameJar = Path.of(gameDirectory).resolve("projectzomboid.jar");
        assumeTrue(Files.isRegularFile(gameJar), "projectzomboid.jar required");
        try (var game = new URLClassLoader(new URL[]{gameJar.toUri().toURL()}, ClassLoader.getPlatformClassLoader());
             var resource = RuntimeLuaBridge.class.getResourceAsStream("/fjl-runtime-lua/FJL_Runtime.lua")) {
            assertNotNull(resource);
            Class<?> platformType = game.loadClass("se.krka.kahlua.j2se.J2SEPlatform");
            Object platform = platformType.getMethod("getInstance").invoke(null);
            Object environment = platformType.getMethod("newTable").invoke(platform);
            String source = new String(resource.readAllBytes(), java.nio.charset.StandardCharsets.UTF_8);
            Object closure = RuntimeLuaBridge.compileRuntimeChunk(source, environment, game);
            Object prototype = closure.getClass().getField("prototype").get(closure);
            assertNotNull(prototype);

            try {
                Class<?> originType = game.loadClass("se.krka.kahlua.vm.ChunkOrigin");
                Object origin = prototype.getClass().getField("origin").get(prototype);
                assertEquals("fjl-runtime-lua/FJL_Runtime.lua", originType.getMethod("filename").invoke(origin));
                for (Object callback : (Object[]) prototype.getClass().getField("prototypes").get(prototype)) {
                    Object callbackOrigin = callback.getClass().getField("origin").get(callback);
                    assertEquals(origin, callbackOrigin);
                }
            } catch (ClassNotFoundException legacyGame) {
                Class<?> compiler = game.loadClass("se.krka.kahlua.luaj.compiler.LuaCompiler");
                Class<?> table = game.loadClass("se.krka.kahlua.vm.KahluaTable");
                Object legacy = compiler.getMethod("loadstring", String.class, String.class, table)
                        .invoke(null, source, "FJL_Runtime.lua", environment);
                Object legacyPrototype = legacy.getClass().getField("prototype").get(legacy);
                var filename = prototype.getClass().getField("filename");
                assertEquals(filename.get(legacyPrototype), filename.get(prototype));
            }
        }
    }
}
