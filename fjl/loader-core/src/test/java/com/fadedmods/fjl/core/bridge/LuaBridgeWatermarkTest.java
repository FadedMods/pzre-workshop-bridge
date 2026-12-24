package com.fadedmods.fjl.core.bridge;

import com.fadedmods.fjl.core.log.FJLLoggerImpl;
import org.junit.jupiter.api.Test;
import org.junit.jupiter.api.io.TempDir;
import zombie.Lua.LuaManager;

import java.nio.file.Files;
import java.nio.file.Path;

import static org.junit.jupiter.api.Assertions.*;

class LuaBridgeWatermarkTest {
    @Test
    void bundlesAndRepairsTheApprovedPng(@TempDir Path home) throws Exception {
        String resource = "ui/FadedJavaLoaderBridge/FJL_Online_Watermark.png";
        Path texture = LuaBridgeBootstrap.extractResource(home, resource);
        byte[] bundled;
        try (var input = LuaBridgeBootstrap.class.getResourceAsStream("/fjl-runtime-lua/" + resource)) {
            assertNotNull(input, "Approved PNG must be a loader-core runtime resource");
            bundled = input.readAllBytes();
        }
        assertArrayEquals(new byte[]{(byte) 137, 80, 78, 71, 13, 10, 26, 10},
                java.util.Arrays.copyOf(bundled, 8));
        Files.write(texture, new byte[]{0});
        assertEquals(texture, LuaBridgeBootstrap.extractResource(home, resource));
        assertArrayEquals(bundled, Files.readAllBytes(texture));
    }

    @Test
    void passesTheExtractedTextureToTheCurrentLuaEnvironment(@TempDir Path home) throws Exception {
        WatermarkRuntime.env.clear();
        WatermarkRuntime.runs = 0;
        LuaManager.FakeTable bridge = new LuaManager.FakeTable();
        WatermarkRuntime.env.rawset("FadedJavaLoaderBridge", bridge);

        assertTrue(LuaBridgeBootstrap.installEmbeddedWatermark(WatermarkRuntime.class,
                WatermarkRuntime.class.getMethod("RunLua", String.class), home,
                FJLLoggerImpl.bootstrap(false)));

        String texture = assertInstanceOf(String.class, bridge.rawget("_watermarkTexturePath"));
        assertFalse(texture.contains("\\"));
        assertTrue(Files.isRegularFile(Path.of(texture)));
        assertEquals(1, WatermarkRuntime.runs);
    }

    @Test
    void bundlesAndRepairsTheWatermarkScript(@TempDir Path home) throws Exception {
        String resource = "client/FadedJavaLoaderBridge/FJLBridge_MainMenuWatermark.lua";
        Path script = LuaBridgeBootstrap.extractScript(home, resource);
        byte[] bundled;
        try (var input = LuaBridgeBootstrap.class.getResourceAsStream("/fjl-runtime-lua/" + resource)) {
            assertNotNull(input);
            bundled = input.readAllBytes();
        }
        Files.writeString(script, "error('modified cosmetic cache')");
        assertEquals(script, LuaBridgeBootstrap.extractScript(home, resource));
        assertArrayEquals(bundled, Files.readAllBytes(script));
    }

    @Test
    void failedCosmeticExtractionLeavesTheInstalledGuardUntouched(@TempDir Path home) throws Exception {
        Path unusableHome = Files.createFile(home.resolve("not-a-directory"));
        WatermarkRuntime.env.clear();
        WatermarkRuntime.runs = 0;
        LuaManager.FakeTable bridge = new LuaManager.FakeTable();
        Object guardFunction = new Object();
        bridge.rawset("checkSelection", guardFunction);
        bridge.rawset("_selectionGuardReady", true);
        WatermarkRuntime.env.rawset("FadedJavaLoaderBridge", bridge);

        assertFalse(LuaBridgeBootstrap.installEmbeddedWatermark(WatermarkRuntime.class,
                WatermarkRuntime.class.getMethod("RunLua", String.class), unusableHome,
                FJLLoggerImpl.bootstrap(false)));

        assertEquals(0, WatermarkRuntime.runs);
        assertSame(guardFunction, bridge.rawget("checkSelection"));
        assertEquals(Boolean.TRUE, bridge.rawget("_selectionGuardReady"));
    }

    public static final class WatermarkRuntime {
        public static final LuaManager.FakeTable env = new LuaManager.FakeTable();
        public static int runs;
        public static Object RunLua(String ignored) {
            runs++;
            ((LuaManager.FakeTable) env.rawget("FadedJavaLoaderBridge")).rawset("_watermarkInstalled", true);
            return null;
        }
    }
}
