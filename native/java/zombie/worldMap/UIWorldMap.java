package zombie.worldMap;

import zombie.characters.IsoPlayer;
import zombie.network.GameClient;

public final class UIWorldMap {
    public boolean shouldShowRemotePlayer(WorldMapRemotePlayer player) {
        if (player == null || !player.hasFullData() || !GameClient.client) return false;
        IsoPlayer viewer = IsoPlayer.getInstance();
        if (viewer == null || viewer.getOnlineID() == player.getOnlineID()) return false;
        return !player.isInvisible() || viewer.isSeeEveryone();
    }
}
