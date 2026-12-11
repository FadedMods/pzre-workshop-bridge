package zombie.ai.states;

import zombie.ai.State;
import zombie.characters.IsoGameCharacter;
import zombie.characters.IsoPlayer;
import zombie.characters.IsoZombie;

public final class LungeState extends State {
    private static final LungeState instance = new LungeState();

    private LungeState() { super(false, false, false, false); }

    public static LungeState instance() { return instance; }

    @Override public void execute(IsoGameCharacter actor) {
        if (!(actor instanceof IsoZombie zombie)) return;
        if (zombie.getTarget() instanceof IsoPlayer player && player.isGhostMode()) {
            zombie.setTarget(null);
            return;
        }
        if (zombie.getTarget() != null) zombie.setForwardDirection(zombie.getForwardDirection());
    }

    @Override public void exit(IsoGameCharacter actor) {
        if (actor instanceof IsoZombie zombie && zombie.getTarget() instanceof IsoGameCharacter target && target.isDead())
            zombie.setTarget(null);
    }
}
