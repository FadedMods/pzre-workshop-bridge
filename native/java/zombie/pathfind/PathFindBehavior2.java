package zombie.pathfind;

import java.util.Objects;
import pzre.bridge.NativeSurvivors;
import zombie.ai.astar.AStarPathFinder;
import zombie.ai.astar.AStarPathFinderResult;
import zombie.ai.astar.Mover;
import zombie.characters.IsoGameCharacter;
import zombie.characters.IsoLivingCharacter;
import zombie.characters.animals.IsoAnimal;
import zombie.iso.Vector2;

/** Short path the native survivor walker can follow. */
public final class PathFindBehavior2 {
    public enum BehaviorResult { Working, Failed, Succeeded }

    public boolean pathNextIsSet;
    public float pathNextX;
    public float pathNextY;

    private final IsoGameCharacter character;
    private final AStarPathFinderResult finder = new AStarPathFinderResult();
    private Path path;
    private IsoGameCharacter targetCharacter;
    private float targetX;
    private float targetY;
    private float targetZ;
    private boolean requested;
    private boolean cancelled;

    public PathFindBehavior2(IsoGameCharacter character) {
        this.character = Objects.requireNonNull(character);
    }

    public void pathToLocationF(float x, float y, float z) { request(x, y, z, null); }

    public void pathToLocation(int x, int y, int z) { pathToLocationF(x + 0.5f, y + 0.5f, z); }

    public void pathToCharacter(IsoGameCharacter target) {
        Objects.requireNonNull(target);
        request(target.getX(), target.getY(), target.getZ(), target);
    }

    private void request(float x, float y, float z, IsoGameCharacter target) {
        NativeSurvivors.Actor actor = character instanceof IsoLivingCharacter living ? living.nativeActor() : null;
        NativeSurvivors.State state = actor == null ? null : actor.stateOrNull();
        if (state == null || !state.active() || state.dead() || !Float.isFinite(x) ||
                !Float.isFinite(y) || !Float.isFinite(z) || Math.floor(z) != Math.floor(state.z())) {
            Failed(character);
            return;
        }
        var candidate = new Path();
        candidate.addNode(state.x(), state.y(), state.z());
        candidate.addNode(x, y, z);
        Succeeded(candidate, character);
        if (path == candidate) targetCharacter = target;
    }

    public AStarPathFinderResult finder() {
        updateSegment();
        return finder;
    }

    public Path path() {
        updateSegment();
        return path;
    }

    public boolean hasMovement() { return path() != null; }
    public float getTargetX() { return targetX; }
    public float getTargetY() { return targetY; }
    public float getTargetZ() { return targetZ; }
    public IsoGameCharacter getTargetChar() { return targetCharacter; }

    public boolean isTargetLocation(float x, float y, float z) {
        return requested && targetCharacter == null
                && Math.abs(x - targetX) < 0.01f
                && Math.abs(y - targetY) < 0.01f
                && Math.floor(z) == Math.floor(targetZ);
    }

    public boolean getIsCancelled() { return cancelled; }

    public float getPathLength() {
        Path current = path();
        return current == null ? 0f : current.length();
    }

    public boolean checkDoorHoppableWindow(float x, float y, float z) { return false; }

    public void Succeeded(Path candidate, Mover mover) {
        if (mover != character) return;
        var endpoint = candidate == null ? null : candidate.getLastNode();
        var actor = character instanceof IsoLivingCharacter living ? living.nativeActor() : null;
        var state = actor == null ? null : actor.stateOrNull();
        if (state == null || !state.active() || state.dead() || endpoint == null ||
                !Float.isFinite(endpoint.z) || Math.floor(endpoint.z) != Math.floor(state.z()) ||
                !actor.moveTo(endpoint.x, endpoint.y)) {
            Failed(mover);
            return;
        }
        requested = true;
        cancelled = false;
        targetCharacter = null;
        targetX = endpoint.x;
        targetY = endpoint.y;
        targetZ = endpoint.z;
        path = candidate;
        updateSegment(state);
    }

    public void Failed(Mover mover) {
        if (mover != character) return;
        cancel();
        finder.progress = AStarPathFinder.PathFindProgress.failed;
    }

    public boolean shouldIgnoreCollisionWithSquare(zombie.iso.IsoGridSquare square) { return false; }

    public BehaviorResult update() {
        return character instanceof IsoAnimal animal ? animal.updateNativePath() : update(0f);
    }

    public BehaviorResult update(float delta) {
        character.getDeferredMovement(new Vector2(0f, 0f));
        character.isAnimationUpdatingThisFrame();
        updateSegment();
        if (pathNextIsSet) return BehaviorResult.Working;
        return finder.progress == AStarPathFinder.PathFindProgress.failed ? BehaviorResult.Failed : BehaviorResult.Succeeded;
    }

    public void cancel() {
        if (requested && character instanceof IsoLivingCharacter living) {
            NativeSurvivors.Actor actor = living.nativeActor();
            NativeSurvivors.State state = actor == null ? null : actor.stateOrNull();
            if (state != null && !state.dead())
                actor.moveTo(state.x(), state.y());
        }
        requested = false;
        cancelled = true;
        path = null;
        pathNextIsSet = false;
        targetCharacter = null;
        finder.progress = AStarPathFinder.PathFindProgress.notrunning;
    }

    private void updateSegment() {
        if (!requested) return;
        NativeSurvivors.Actor actor = ((IsoLivingCharacter) character).nativeActor();
        updateSegment(actor == null ? null : actor.stateOrNull());
    }

    private void updateSegment(NativeSurvivors.State state) {
        if (state == null || !state.active() || state.dead()) {
            Failed(character);
            return;
        }
        float dx = targetX - state.x();
        float dy = targetY - state.y();
        pathNextIsSet = dx * dx + dy * dy > 0.0064f;
        if (pathNextIsSet) {
            pathNextX = targetX;
            pathNextY = targetY;
            PathNode node = path.getNode(0);
            node.x = state.x();
            node.y = state.y();
            node.z = state.z();
        } else {
            requested = false;
            path = null;
        }
        finder.progress = AStarPathFinder.PathFindProgress.found;
    }
}
