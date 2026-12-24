package com.fadedmods.fjl.core.bridge;

import com.fadedmods.fjl.core.log.FJLLoggerImpl;
import org.junit.jupiter.api.Test;
import zombie.network.GameServer;

import static org.junit.jupiter.api.Assertions.assertEquals;
import static org.junit.jupiter.api.Assertions.assertTrue;

class PzServerConnectionControllerTest {

    @Test
    void kicksAndDisconnectsMatchingConnection() {
        FakePlayer player = new FakePlayer((short) 17, "alice");
        GameServer.FakeConnection connection = new GameServer.FakeConnection();
        connection.players[0] = player;
        connection.playerIds[0] = 17;
        GameServer.SlotToConnection = new GameServer.FakeConnection[]{connection};

        assertTrue(PzServerConnectionController.disconnect(
                player, "FJL plugin mismatch: hash_mismatch", FJLLoggerImpl.bootstrap(true)));
        assertTrue(connection.kicked);
        assertEquals("UI_Policy_KickReason", GameServer.lastKickKey);
        assertEquals("FJLPluginMismatch", connection.disconnectReason);
    }

    public record FakePlayer(short onlineId, String username) {
        public short getOnlineID() {
            return onlineId;
        }

        public String getUsername() {
            return username;
        }
    }
}
