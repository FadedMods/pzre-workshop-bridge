package com.fadedmods.fjl.core.bridge;

import com.fadedmods.fjl.api.FJLLogger;

import java.lang.reflect.Array;
import java.lang.reflect.Field;
import java.lang.reflect.Method;
import java.lang.reflect.Modifier;

/** Build-isolated reflection adapter for the verified PZ 42.20 server disconnect path. */
final class PzServerConnectionController {

    private static final int MAX_REASON_LENGTH = 2_048;

    private PzServerConnectionController() {
    }

    static boolean disconnect(Object player, String reason, FJLLogger logger) {
        if (player == null) {
            logger.error("Cannot disconnect FJL-incompatible client: player is null");
            return false;
        }
        String safeReason = sanitizeReason(reason);
        try {
            ClassLoader gameLoader = player.getClass().getClassLoader();
            Class<?> gameServer = Class.forName("zombie.network.GameServer", false, gameLoader);
            Object connection = findConnection(gameServer, player);
            if (connection == null) {
                logger.error("Cannot disconnect FJL-incompatible client: no PZ connection for "
                        + describePlayer(player));
                return false;
            }
            Method kick = findKickMethod(gameServer, connection.getClass());
            kick.invoke(null, connection, "UI_Policy_KickReason", safeReason);
            Method forceDisconnect = connection.getClass().getMethod("forceDisconnect", String.class);
            forceDisconnect.invoke(connection, "FJLPluginMismatch");
            logger.warn("Disconnected " + describePlayer(player) + ": " + safeReason.replace('\n', ' '));
            return true;
        } catch (ReflectiveOperationException | RuntimeException e) {
            logger.error("Failed to disconnect FJL-incompatible client " + describePlayer(player), e);
            return false;
        }
    }

    private static Object findConnection(Class<?> gameServer, Object player) throws ReflectiveOperationException {
        Field slots = gameServer.getField("SlotToConnection");
        Object connections = slots.get(null);
        if (connections == null || !connections.getClass().isArray()) {
            return null;
        }
        short onlineId = onlineId(player);
        int length = Array.getLength(connections);
        for (int i = 0; i < length; i++) {
            Object connection = Array.get(connections, i);
            if (connection == null) {
                continue;
            }
            if (connectionContainsPlayer(connection, player, onlineId)) {
                return connection;
            }
        }
        return null;
    }

    private static boolean connectionContainsPlayer(Object connection, Object player, short onlineId)
            throws ReflectiveOperationException {
        Field players = connection.getClass().getField("players");
        Object playerArray = players.get(connection);
        if (playerArray != null && playerArray.getClass().isArray()) {
            for (int i = 0; i < Array.getLength(playerArray); i++) {
                if (Array.get(playerArray, i) == player) {
                    return true;
                }
            }
        }
        Field ids = connection.getClass().getField("playerIds");
        Object idArray = ids.get(connection);
        if (idArray != null && idArray.getClass().isArray()) {
            for (int i = 0; i < Array.getLength(idArray); i++) {
                if (((Number) Array.get(idArray, i)).shortValue() == onlineId) {
                    return true;
                }
            }
        }
        return false;
    }

    private static Method findKickMethod(Class<?> gameServer, Class<?> connectionClass)
            throws NoSuchMethodException {
        for (Method method : gameServer.getMethods()) {
            Class<?>[] parameters = method.getParameterTypes();
            if (method.getName().equals("kick") && Modifier.isStatic(method.getModifiers())
                    && parameters.length == 3
                    && parameters[0].isAssignableFrom(connectionClass)
                    && parameters[1] == String.class && parameters[2] == String.class) {
                return method;
            }
        }
        throw new NoSuchMethodException("GameServer.kick(IConnection,String,String)");
    }

    private static short onlineId(Object player) throws ReflectiveOperationException {
        Object value = player.getClass().getMethod("getOnlineID").invoke(player);
        return ((Number) value).shortValue();
    }

    private static String describePlayer(Object player) {
        if (player == null) {
            return "unknown player";
        }
        try {
            Object username = player.getClass().getMethod("getUsername").invoke(player);
            return "player " + username + " (onlineId=" + onlineId(player) + ")";
        } catch (ReflectiveOperationException | RuntimeException e) {
            return "player " + player.getClass().getName();
        }
    }

    private static String sanitizeReason(String reason) {
        String value = reason == null || reason.isBlank()
                ? "FJL multiplayer compatibility verification failed" : reason.trim();
        value = value.replace('\u0000', ' ');
        return value.length() <= MAX_REASON_LENGTH ? value : value.substring(0, MAX_REASON_LENGTH);
    }
}
