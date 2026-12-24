package zombie.network;

import java.util.ArrayList;

public final class GameClient {
    public static final GameClient instance = new GameClient();
    public static String ip = "127.0.0.1";
    public static boolean client;
    public static int port = 16261;
    public static final FakeConnection connection = new FakeConnection();
    public final ArrayList<String> serverMods = new ArrayList<>();

    public static final class FakeConnection {
        public String reason;
        public void forceDisconnect(String value) { reason = value; }
    }
}
