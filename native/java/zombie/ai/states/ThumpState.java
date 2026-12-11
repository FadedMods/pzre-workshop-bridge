package zombie.ai.states;

import zombie.ai.State;
import zombie.characters.IsoPlayer;

public final class ThumpState extends State {
    private static final ThumpState instance = new ThumpState();

    private ThumpState() { super(false, false, false, false); }

    public static ThumpState instance() { return instance; }

    /** Finds the living player handles supported by this build inside the supplied square bounds. */
    public IsoPlayer findPlayer(int minX, int maxX, int minY, int maxY, int z) {
        for (IsoPlayer player : IsoPlayer.players) {
            if (player == null || player.isGhostMode()) continue;
            var square = player.getCurrentSquare();
            if (square != null && square.getZ() == z && square.getX() >= minX && square.getX() <= maxX &&
                    square.getY() >= minY && square.getY() <= maxY) return player;
        }
        return null;
    }
}
