package zombie.network;

import java.util.HashMap;
import zombie.characters.IsoPlayer;

public final class GameServer {
    private GameServer() {}

    public static volatile boolean server;
    public static final HashMap<Short, IsoPlayer> IDToPlayerMap = new HashMap<>();
}
