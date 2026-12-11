package zombie.ai.states;

import zombie.ai.State;
import zombie.characters.IsoGameCharacter;
import zombie.characters.IsoPlayer;
import zombie.characters.IsoZombie;

public final class LungeNetworkState extends State {
    private static final LungeNetworkState instance = new LungeNetworkState();

    private LungeNetworkState() { super(false, false, false, false); }

    public static LungeNetworkState instance() { return instance; }

    @Override public void execute(IsoGameCharacter actor) {
        if (actor instanceof IsoZombie zombie && zombie.getTarget() instanceof IsoPlayer player && player.isGhostMode())
            zombie.setTarget(null);
    }
}
