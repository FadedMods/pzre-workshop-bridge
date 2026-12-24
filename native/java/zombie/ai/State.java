package zombie.ai;

import zombie.characters.IsoGameCharacter;
import zombie.core.skinnedmodel.advancedanimation.AnimEvent;
import zombie.core.skinnedmodel.advancedanimation.AnimLayer;
import zombie.core.skinnedmodel.animation.AnimationTrack;

public abstract class State {
    private final boolean syncOnEnter;
    private final boolean syncOnExit;

    protected State(boolean syncOnEnter, boolean syncOnExit, boolean enter, boolean exit) {
        this.syncOnEnter = syncOnEnter;
        this.syncOnExit = syncOnExit;
    }

    public String getName() { return getClass().getSimpleName(); }
    public final boolean isSyncOnEnter() { return syncOnEnter; }
    public final boolean isSyncOnExit() { return syncOnExit; }

    public void enter(IsoGameCharacter actor) {}
    public void execute(IsoGameCharacter actor) {}
    public void exit(IsoGameCharacter actor) {}
    public void animEvent(IsoGameCharacter actor, AnimLayer layer, AnimationTrack track, AnimEvent event) {}

    public static final class Param<T> {
        public T get(IsoGameCharacter actor) { return actor.get(this); }
    }

    public enum Stage {
        Enter, Execute, Exit;
    }

    public zombie.UpdateSchedulerSimulationLevel getMinimumSimulationLevel() { return null; }
}
