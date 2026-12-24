package zombie.iso;

import java.util.Objects;
import java.util.concurrent.atomic.AtomicInteger;
import zombie.ai.astar.Mover;
import zombie.characters.IsoLivingCharacter;
import zombie.iso.sprite.IsoSprite;

public class IsoMovingObject extends IsoObject implements Mover {
    private static final AtomicInteger nextId = new AtomicInteger();
    protected final int id = nextId.getAndIncrement();

    public IsoMovingObject() { this(null, true); }

    public IsoMovingObject(boolean addToCell) { this(null, addToCell); }

    public IsoMovingObject(IsoSprite sprite, boolean addToCell) {
        // Native actor creation owns cell membership for both attached and detached Java views.
        super(null, sprite, false);
    }

    public static int getIDCount() { return nextId.get(); }
    public static void setIDCount(int value) { nextId.set(value); }
    public int getID() { return id; }

    public IsoGridSquare getCurrentSquare() { return super.getSquare(); }

    @Override public IsoGridSquare getSquare() { return getCurrentSquare(); }

    public float DistToSquared(float x, float y) {
        float dx = getX() - x;
        float dy = getY() - y;
        return dx * dx + dy * dy;
    }

    public boolean checkVaultOver() { return false; }

    public boolean shouldIgnoreCollisionWithSquare(IsoGridSquare square) { return false; }

    public void moveUnmodded(float dx, float dy) { moveUnmoddedInternal(dx, dy); }

    protected final void moveUnmoddedInternal(float dx, float dy) {
        if (!(this instanceof IsoLivingCharacter living) || !Float.isFinite(dx) || !Float.isFinite(dy)) return;
        var actor = living.nativeActor();
        var state = actor == null ? null : actor.stateOrNull();
        if (state != null && state.active() && !state.dead()) actor.moveTo(state.x() + dx, state.y() + dy);
    }

    public float DistToSquared(IsoMovingObject other) {
        Objects.requireNonNull(other);
        return DistToSquared(other.getX(), other.getY());
    }

    public void separate() {  }

    public float DistTo(zombie.iso.IsoMovingObject p0) { return 0; }
    public float DistToProper(zombie.iso.IsoObject p0) { return 0; }
    public boolean isOutlineHighlight(int p0) { return false; }
    public void setOutlineHighlight(int p0, boolean p1) {  }
    public zombie.UpdateSchedulerSimulationLevel getMinimumSimulationLevel() { return null; }
}
