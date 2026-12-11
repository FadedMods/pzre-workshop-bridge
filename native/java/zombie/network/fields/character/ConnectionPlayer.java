package zombie.network.fields.character;

import zombie.characters.IsoPlayer;

public class ConnectionPlayer {
    private IsoPlayer player;

    public void set(IsoPlayer player) { this.player = player; }

    public IsoPlayer getPlayer() { return player == IsoPlayer.getInstance() ? player : null; }
}
