package com.fadedmods.fjl.core.enabled;

import com.fadedmods.fjl.core.LoaderEngine;

import java.lang.reflect.Field;
import java.util.ArrayList;
import java.util.Collection;
import java.util.List;

/** Checks the server's downloaded mod list before its world/save state is consumed. */
public final class MultiplayerSelectionGuard {
    private record Pending(String mods, String target, String message) {}
    private static volatile Pending pending;

    private MultiplayerSelectionGuard() {
    }

    public static boolean allow(Object connectionState) {
        String mods = "";
        String target = "";
        try {
            ClassLoader gameLoader = connectionState.getClass().getClassLoader();
            Class<?> client = Class.forName("zombie.network.GameClient", false, gameLoader);
            Object instance = client.getField("instance").get(null);
            Object values = client.getField("serverMods").get(instance);
            if (!(values instanceof Collection<?> collection)) {
                throw new IllegalStateException("GameClient.serverMods is not a collection");
            }
            List<String> ids = new ArrayList<>();
            for (Object value : collection) {
                if (!(value instanceof String id)) {
                    throw new IllegalStateException("Server mod list contains a non-string ID");
                }
                ids.add(id);
            }
            mods = String.join("\n", ids);
            String host = (String) client.getField("ip").get(null);
            int port = client.getField("port").getInt(null);
            target = reconnectTarget(host, port);
            PluginSelectionSession.Check check = PluginSelectionSession.INSTANCE.beginWorldLoading(mods, target);
            if (check.compatible()) {
                pending = null;
                return true;
            }
            String message = check.message() + (target.equals("server") && check.restartPossible()
                    ? " Restart through Steam, then rejoin this server manually; its connection address is unavailable." : "");
            pending = new Pending(mods, target, message);
            refuseConnection(connectionState, message);
            return false;
        } catch (ReflectiveOperationException | RuntimeException | LinkageError failure) {
            String message = "FJL could not verify the server's Java plugins before joining: " + failure.getMessage();
            pending = new Pending(mods, target, message);
            log(message, failure);
            refuseConnection(connectionState, message);
            return false;
        }
    }

    static String reconnectTarget(String host, int port) {
        // Steam lobby/relay IDs and unavailable addresses are not game-server endpoints.
        if (host == null || host.isBlank() || host.equalsIgnoreCase("null") || host.matches("[0-9]+")) return "server";
        String target = "server|" + host + ":" + port;
        try {
            ModSelectionRequest.validateTarget(target);
            return target;
        } catch (IllegalArgumentException unsupportedAddress) {
            return "server";
        }
    }

    private static void refuseConnection(Object state, String message) {
        // Each cleanup step is independent: even a missing UI event must not allow Finish to continue.
        ClassLoader loader = state == null ? ClassLoader.getSystemClassLoader() : state.getClass().getClassLoader();
        try {
            if (state != null) {
                Field field = state.getClass().getDeclaredField("state");
                field.setAccessible(true);
                Object exit = java.util.Arrays.stream(field.getType().getEnumConstants())
                        .filter(value -> value instanceof Enum<?> e && e.name().equals("Exit"))
                        .findFirst().orElseThrow(() -> new IllegalStateException("Connection Exit state is missing"));
                field.set(state, exit);
            }
        } catch (ReflectiveOperationException | RuntimeException failure) {
            log("Failed to set the refused connection to Exit", failure);
        }
        try {
            Class<?> client = Class.forName("zombie.network.GameClient", false, loader);
            Object connection = client.getField("connection").get(null);
            if (connection != null) {
                connection.getClass().getMethod("forceDisconnect", String.class)
                        .invoke(connection, "FJLJavaSelectionMismatch");
            }
        } catch (ReflectiveOperationException | RuntimeException | LinkageError failure) {
            log("Failed to disconnect the refused server connection", failure);
        }
        notifyLua(loader, "OnConnectFailed", message);
        // The shipped bridge consumes pending selections on connection-state changes.
        // Finish can exit without another native event, so publish the disconnection
        // after the failure screen has stopped connecting. This also works with the
        // existing 0.4.2 bridge; no companion-mod upgrade is required.
        notifyLua(loader, "OnConnectionStateChanged", "Disconnected");
        log("Blocked server world loading: " + message, null);
    }

    private static void notifyLua(ClassLoader loader, String event, String value) {
        try {
            Class<?> events = Class.forName("zombie.Lua.LuaEventManager", false, loader);
            events.getMethod("triggerEvent", String.class, Object.class).invoke(null, event, value);
        } catch (ReflectiveOperationException | RuntimeException | LinkageError failure) {
            log("Could not notify the refused server connection through " + event, failure);
        }
    }

    public static String getPendingMods() { Pending value = pending; return value == null ? "" : value.mods(); }
    public static String getPendingTarget() { Pending value = pending; return value == null ? "" : value.target(); }
    public static String getPendingMessage() { Pending value = pending; return value == null ? "" : value.message(); }
    public static void clearPending() { pending = null; }

    private static void log(String message, Throwable failure) {
        LoaderEngine engine = LoaderEngine.getInstance();
        if (engine != null && engine.getLogger() != null) {
            if (failure == null) engine.getLogger().warn(message);
            else engine.getLogger().error(message, failure);
        } else {
            System.err.println("[FJL] " + message);
        }
    }
}
