package zombie.worldMap;

import zombie.characters.IsoPlayer;

public final class WorldMapRemotePlayer {
    private final short onlineId;
    private String username = "";
    private boolean invisible;
    private boolean hasFullData;

    public WorldMapRemotePlayer(short onlineId) { this.onlineId = onlineId; }

    public short getOnlineID() { return onlineId; }
    public String getUsername() { return username; }
    public boolean isInvisible() { return invisible; }
    public boolean hasFullData() { return hasFullData; }

    public void setPlayer(IsoPlayer player) {
        if (player == null || player.getOnlineID() != onlineId) {
            hasFullData = false;
            return;
        }
        username = player.getUsername();
        invisible = player.isGhostMode();
        hasFullData = true;
    }
}
