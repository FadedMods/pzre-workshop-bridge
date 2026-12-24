package com.fadedmods.fjl.core.enabled;

import com.fadedmods.fjl.core.LoaderEngine;

import java.util.ArrayList;
import java.util.Collection;
import java.util.List;

/** Last Java-side check before world creation/loading, including paths that bypass menu Lua. */
public final class SingleplayerSelectionGuard {
    private SingleplayerSelectionGuard() {}

    public static void requireCompatible(Class<?> hostClass) {
        String failureMessage;
        try {
            ClassLoader loader = hostClass.getClassLoader();
            Class<?> client = Class.forName("zombie.network.GameClient", false, loader);
            if (client.getField("client").getBoolean(null)) return; // checked before ConnectToServerState.Finish
            Class<?> filesystem = Class.forName("zombie.ZomboidFileSystem", false, loader);
            Object instance = filesystem.getField("instance").get(null);
            Object value = filesystem.getMethod("getModIDs").invoke(instance);
            if (!(value instanceof Collection<?> collection)) {
                throw new IllegalStateException("The game's activated mod list is unavailable");
            }
            List<String> ids = new ArrayList<>();
            for (Object item : collection) {
                if (!(item instanceof String id)) throw new IllegalStateException("Invalid activated mod ID");
                ids.add(id);
            }
            PluginSelectionSession.Check result = PluginSelectionSession.INSTANCE.beginWorldLoading(String.join("\n", ids), "menu");
            if (result.compatible()) return;
            failureMessage = result.message();
        } catch (ReflectiveOperationException | RuntimeException | LinkageError failure) {
            failureMessage = "FJL could not verify Java before world loading: " + failure.getMessage();
        }
        LoaderEngine engine = LoaderEngine.getInstance();
        String message = "FJL blocked world creation/loading: " + failureMessage;
        if (engine != null && engine.getLogger() != null) engine.getLogger().error(message);
        else System.err.println(message);
        // A normal exception from a transformer is ignored; this exception is in the game's
        // executing method body and stops it before any original world code is entered.
        throw new IllegalStateException(message);
    }
}
