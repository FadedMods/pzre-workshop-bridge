package com.fadedmods.fjl.core.bridge;

import com.fadedmods.fjl.api.FJLEnvironment;
import com.fadedmods.fjl.core.log.FJLLoggerImpl;
import org.junit.jupiter.api.Test;
import org.junit.jupiter.api.io.TempDir;
import se.krka.kahlua.vm.JavaFunction;
import se.krka.kahlua.vm.LuaCallFrame;
import zombie.Lua.LuaManager;

import java.util.List;
import java.nio.file.Files;
import java.nio.file.Path;

import static org.junit.jupiter.api.Assertions.assertEquals;
import static org.junit.jupiter.api.Assertions.assertFalse;
import static org.junit.jupiter.api.Assertions.assertNotNull;
import static org.junit.jupiter.api.Assertions.assertTrue;

class LuaBridgeBindingTest {

    @Test
    void bundledGuardSurvivesAChangedExtractedFile(@TempDir Path home) throws Exception {
        Path first = LuaBridgeBootstrap.extractScript(home,
                "client/FadedJavaLoaderBridge/FJLBridge_SelectionGuard.lua");
        String bundled = Files.readString(first);
        assertTrue(bundled.contains("_selectionGuardReady = true"));
        Files.writeString(first, "error('modified cache')");
        Path reloaded = LuaBridgeBootstrap.extractScript(home,
                "client/FadedJavaLoaderBridge/FJLBridge_SelectionGuard.lua");
        assertEquals(first, reloaded);
        assertEquals(bundled, Files.readString(reloaded));
    }

    @Test
    void onlyTheGameMainScreenTriggersBundledGuard() {
        assertTrue(LuaBridgeBootstrap.isMainScreenScript(
                "E:/SteamLibrary/steamapps/common/ProjectZomboid/media/lua/client/OptionScreens/MainScreen.lua"));
        assertTrue(LuaBridgeBootstrap.isMainScreenScript("media\\lua\\client\\OptionScreens\\MainScreen.lua"));
        assertFalse(LuaBridgeBootstrap.isMainScreenScript("OtherMod/MainScreen.lua"));
        assertFalse(LuaBridgeBootstrap.isMainScreenScript("OptionScreens/MainScreen.lua"));
    }

    @Test
    void recognizesOnlyBridgeSharedScript() {
        assertTrue(LuaBridgeBootstrap.isBridgeScript(
                "C:/Users/Test/Zomboid/mods/FadedJavaLoaderBridge/42/media/lua/shared/"
                        + "FadedJavaLoaderBridge/FJLBridge_Shared.lua"));
        assertTrue(LuaBridgeBootstrap.isBridgeScript(
                "fadedjavaloaderbridge\\fjlbridge_shared.lua"));
        assertFalse(LuaBridgeBootstrap.isBridgeScript("OtherMod/FJLBridge_Shared.lua"));
    }

    @Test
    void bindsNarrowFunctionsAndInvokesJavaBind() throws Exception {
        LuaManager.env.clear();
        LuaManager.FakeTable bridge = new LuaManager.FakeTable();
        Object javaBindMarker = new Object();
        bridge.rawset("_javaBind", javaBindMarker);
        LuaManager.env.rawset("FadedJavaLoaderBridge", bridge);
        LuaBridgeFacade.INSTANCE.configure(FJLEnvironment.SERVER, List.of());

        ReflectiveLuaBridgeBinder.bind(LuaBridgeFacade.INSTANCE, FJLLoggerImpl.bootstrap(true));

        assertNotNull(bridge.rawget("beginHandshake"));
        assertNotNull(bridge.rawget("validateHandshake"));
        assertNotNull(bridge.rawget("disconnectPlayer"));
        assertNotNull(bridge.rawget("getRefusalText"));
        assertNotNull(bridge.rawget("getRefusedPluginsJson"));
        assertEquals(2, LuaManager.caller.lastArguments.length);

        JavaFunction bootstrapReady = (JavaFunction) bridge.rawget("isBootstrapReady");
        assertNotNull(bootstrapReady);
        var bootstrapFrame = new LuaCallFrame(List.of());
        assertEquals(1, bootstrapReady.call(bootstrapFrame, 0));
        assertEquals(Boolean.FALSE, bootstrapFrame.results().getFirst());

        JavaFunction compare = (JavaFunction) bridge.rawget("compareManifests");
        String empty = "{\"schemaVersion\":1,\"plugins\":[]}";
        LuaCallFrame frame = new LuaCallFrame(List.of(empty, empty));
        assertEquals(2, compare.call(frame, 2));
        assertEquals(Boolean.TRUE, frame.results().get(0));
        assertEquals(null, frame.results().get(1));
    }
}
