package zombie.network;

public final class GameServer {
    public static FakeConnection[] SlotToConnection = new FakeConnection[0];
    public static String lastKickKey;
    public static String lastKickReason;

    private GameServer() {
    }

    public static void kick(FakeConnection connection, String key, String reason) {
        connection.kicked = true;
        lastKickKey = key;
        lastKickReason = reason;
    }

    public static final class FakeConnection {
        public Object[] players = new Object[4];
        public short[] playerIds = new short[]{-1, -1, -1, -1};
        public boolean kicked;
        public String disconnectReason;

        public void forceDisconnect(String reason) {
            disconnectReason = reason;
        }
    }
}
