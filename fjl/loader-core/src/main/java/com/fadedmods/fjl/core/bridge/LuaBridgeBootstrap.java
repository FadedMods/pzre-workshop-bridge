package com.fadedmods.fjl.core.bridge;

import com.fadedmods.fjl.core.LoaderEngine;
import com.fadedmods.fjl.api.FJLEnvironment;
import com.fadedmods.fjl.api.FJLLogger;
import com.fadedmods.fjl.api.LoaderConstants;

import java.io.IOException;
import java.io.InputStream;
import java.lang.reflect.Method;
import java.nio.file.Files;
import java.nio.file.Path;
import java.security.MessageDigest;
import java.util.HexFormat;
import java.util.Locale;

/** Callback injected into PZ's Lua loader for the verified bridge script only. */
public final class LuaBridgeBootstrap {

    private static final String BRIDGE_SCRIPT_SUFFIX =
            "/fadedjavaloaderbridge/fjlbridge_shared.lua";
    private static final ThreadLocal<Boolean> INSTALLING = ThreadLocal.withInitial(() -> false);

    private LuaBridgeBootstrap() {
    }

    public static void onLuaFileLoaded(String path) {
        if (INSTALLING.get() || (!isBridgeScript(path) && !isMainScreenScript(path))) {
            return;
        }
        LoaderEngine engine = LoaderEngine.getInstance();
        if (engine == null || engine.getLogger() == null) {
            System.err.println("[FJL] Lua bridge script loaded before the loader was initialized");
            return;
        }
        try {
            if (isMainScreenScript(path) && engine.getEnvironment() == FJLEnvironment.CLIENT) {
                if (engine.isSafeMode()) return;
                installEmbeddedBridge(engine);
                return;
            }
            ReflectiveLuaBridgeBinder.bind(LuaBridgeFacade.INSTANCE, engine.getLogger());
            engine.notifyGameReady();
        } catch (Throwable failure) {
            engine.getLogger().error("Failed to bind the FJL Lua multiplayer bridge", failure);
        }
    }

    /** The callback runs after MainScreen's definitions, before its menu-entry events fire. */
    private static void installEmbeddedBridge(LoaderEngine engine) throws Exception {
        INSTALLING.set(true);
        try {
            ClassLoader gameLoader = Thread.currentThread().getContextClassLoader();
            if (gameLoader == null) {
                gameLoader = LuaBridgeBootstrap.class.getClassLoader();
            }
            Class<?> luaManager = Class.forName("zombie.Lua.LuaManager", false, gameLoader);
            Method runLua = luaManager.getMethod("RunLua", String.class);
            // PZ validates Lua and texture paths against its own cache, install and mod roots.
            // The FJL data root can be configured separately from PZ's active cache.
            Class<?> fileSystem = Class.forName("zombie.ZomboidFileSystem", false, gameLoader);
            Object instance = fileSystem.getField("instance").get(null);
            String cacheDir = (String) fileSystem.getMethod("getCacheDir").invoke(instance);
            Path home = Path.of(cacheDir).resolve(LoaderConstants.LOADER_DIR_NAME);
            Path shared = extractScript(home, "shared/FadedJavaLoaderBridge/FJLBridge_Shared.lua");
            runLua.invoke(null, shared.toString());
            ReflectiveLuaBridgeBinder.bind(LuaBridgeFacade.INSTANCE, engine.getLogger());
            Path guard = extractScript(home, "client/FadedJavaLoaderBridge/FJLBridge_SelectionGuard.lua");
            runLua.invoke(null, guard.toString());
            requireSelectionGuardReady(luaManager);
            engine.notifyGameReady();
            engine.getLogger().info("Installed bundled FJL Java selection guard after MainScreen.lua");
            installEmbeddedWatermark(luaManager, runLua, home, engine.getLogger());
        } finally {
            INSTALLING.remove();
        }
    }

    /** Cosmetic failures must never prevent the selection guard or game-ready callbacks. */
    static boolean installEmbeddedWatermark(Class<?> luaManager, Method runLua, Path home, FJLLogger logger) {
        try {
            Object environment = luaManager.getField("env").get(null);
            Object table = environment.getClass().getMethod("rawget", Object.class)
                    .invoke(environment, "FadedJavaLoaderBridge");
            if (table == null) {
                throw new IllegalStateException("FadedJavaLoaderBridge Lua table was not created");
            }
            try {
                Path texture = extractResource(home, "ui/FadedJavaLoaderBridge/FJL_Online_Watermark.png");
                table.getClass().getMethod("rawset", Object.class, Object.class)
                        .invoke(table, "_watermarkTexturePath", texture.toString().replace('\\', '/'));
            } catch (Exception textureFailure) {
                // The separate badge can still use the optional mod's texture.
                logger.warn("FJL menu texture could not be extracted; trying the optional mod texture", textureFailure);
            }
            Path script = extractScript(home, "client/FadedJavaLoaderBridge/FJLBridge_MainMenuWatermark.lua");
            runLua.invoke(null, script.toString());
            Object ready = table.getClass().getMethod("rawget", Object.class)
                    .invoke(table, "_watermarkInstalled");
            if (!Boolean.TRUE.equals(ready)) {
                throw new IllegalStateException("The bundled FJL menu watermark did not finish installing");
            }
            return true;
        } catch (Throwable failure) {
            logger.warn("FJL menu watermark is unavailable; Java selection checks remain active", failure);
            return false;
        }
    }

    private static void requireSelectionGuardReady(Class<?> luaManager) throws ReflectiveOperationException {
        Object environment = luaManager.getField("env").get(null);
        Object table = environment.getClass().getMethod("rawget", Object.class)
                .invoke(environment, "FadedJavaLoaderBridge");
        Object ready = table == null ? null : table.getClass().getMethod("rawget", Object.class)
                .invoke(table, "_selectionGuardReady");
        if (!Boolean.TRUE.equals(ready)) {
            throw new IllegalStateException("The bundled FJL Lua selection guard did not finish installing;"
                    + " inspect console.txt for Lua errors");
        }
    }

    static Path extractScript(Path home, String resource) throws Exception {
        return extractResource(home, resource);
    }

    static Path extractResource(Path home, String resource) throws Exception {
        byte[] bytes;
        try (InputStream input = LuaBridgeBootstrap.class.getResourceAsStream("/fjl-runtime-lua/" + resource)) {
            if (input == null) {
                throw new IOException("Missing bundled FJL runtime resource: " + resource);
            }
            bytes = input.readAllBytes();
        }
        String hash = HexFormat.of().formatHex(MessageDigest.getInstance("SHA-256").digest(bytes));
        Path directory = home.resolve("runtime-lua").resolve(LoaderConstants.VERSION).resolve(hash);
        Files.createDirectories(directory);
        Path script = directory.resolve(Path.of(resource).getFileName());
        if (!Files.isRegularFile(script) || !java.util.Arrays.equals(bytes, Files.readAllBytes(script))) {
            Files.write(script, bytes);
        }
        return script;
    }

    public static boolean isBound() {
        return ReflectiveLuaBridgeBinder.isBound();
    }

    static boolean isBridgeScript(String path) {
        if (path == null || path.isBlank()) {
            return false;
        }
        String normalized = path.replace('\\', '/').toLowerCase(Locale.ROOT);
        return normalized.endsWith(BRIDGE_SCRIPT_SUFFIX)
                || normalized.equals("fadedjavaloaderbridge/fjlbridge_shared.lua");
    }

    static boolean isMainScreenScript(String path) {
        if (path == null || path.isBlank()) {
            return false;
        }
        String normalized = path.replace('\\', '/').toLowerCase(Locale.ROOT);
        return normalized.endsWith("/media/lua/client/optionscreens/mainscreen.lua")
                || normalized.equals("media/lua/client/optionscreens/mainscreen.lua");
    }
}
