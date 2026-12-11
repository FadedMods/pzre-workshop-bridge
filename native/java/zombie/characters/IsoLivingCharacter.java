package zombie.characters;

import java.util.Objects;
import java.util.function.Consumer;
import pzre.bridge.NativeLua;
import pzre.bridge.NativeSurvivors;
import pzre.bridge.NativeSurvivorEquipment;
import pzre.bridge.NativeTraversal;
import pzre.bridge.NativeSurvivors.Actor;
import pzre.bridge.NativeSurvivors.State;
import se.krka.kahlua.vm.KahluaTable;
import zombie.inventory.ItemContainer;
import zombie.inventory.InventoryItemFactory;
import zombie.inventory.types.HandWeapon;
import zombie.inventory.StagedItemContainer;
import zombie.iso.IsoCell;
import zombie.iso.IsoDirections;
import zombie.iso.IsoGridSquare;
import zombie.iso.IsoObject;
import zombie.iso.Vector2;

/** A character whose published physical body belongs to the native world. */
public class IsoLivingCharacter extends IsoGameCharacter {
    public final HandWeapon bareHands;
    private final IsoCell cell;
    private float x;
    private float y;
    private float z;
    private float health = Float.NaN;
    private Vector2 stagedFacing;
    private boolean sceneCulled;
    private boolean retired;
    private boolean lastKnownDead;
    private Actor actor;
    private KahluaTable modData;
    private byte[] stagedState;
    private byte[] stagedEquipment;
    private StagedItemContainer stagedInventory;
    private IsoGridSquare stagingSquare;
    private IsoGridSquare lastSquare;

    public IsoLivingCharacter(IsoCell cell, float x, float y, float z) {
        this.cell = Objects.requireNonNull(cell, "cell");
        requireCell();
        position(x, y, z);
        bareHands = InventoryItemFactory.CreateItem("Base.BareHands");
    }

    public Actor nativeActor() {
        return getCell() == null ? null : actor;
    }

    public boolean isDoShove() { return hasActorStatus(NativeTraversal.DO_SHOVE); }

    @Override
    public IsoCell getCell() {
        return !retired && cell == IsoCell.getInstance() ? cell : null;
    }

    protected final void requireCell() {
        if (getCell() == null)
            throw new IllegalStateException("Character belongs to a closed native world");
    }

    protected final KahluaTable stagedModData() { return modData; }

    protected final void stageSavedBody(State state, byte[] nativeState, byte[] equipment, KahluaTable data) {
        requireCell();
        if (actor != null) throw new IllegalStateException("Survivor already has a native body");
        position(state.x(), state.y(), state.z());
        stagedFacing = new Vector2(state.forwardX(), state.forwardY());
        health = state.health();
        modData = Objects.requireNonNull(data, "data");
        stagedState = Objects.requireNonNull(nativeState, "nativeState");
        stagedEquipment = Objects.requireNonNull(equipment, "equipment");
    }

    @Override
    public KahluaTable getModData() {
        requireCell();
        if (actor != null)
            return NativeLua.survivorModData(actor.world(), actor.id());
        if (modData == null)
            modData = NativeLua.newTable();
        return modData;
    }

    @Override
    public ItemContainer getInventory() {
        Actor body = nativeActor();
        if (body != null) return body.inventory();
        if (getCell() == null) return null;
        if (stagedInventory == null) stagedInventory = new StagedItemContainer(this, 8);
        return stagedInventory;
    }

    public void addToWorld() { materialize(null, null); }

    protected final void materialize(Actor existing, Consumer<Actor> initialize) {
        requireCell();
        if (actor != null)
            return;
        if (existing != null) {
            if (existing.state().dead())
                throw new IllegalStateException("A dead native survivor cannot reattach");
            if (initialize != null)
                initialize.accept(existing);
            actor = existing;
            discardStagedEquipment();
            materializeVitals(existing.world(), existing.id(), true);
            finishVitals();
            stagedState = null;
            stagedEquipment = null;
            modData = null;
            lastSquare = null;
            stagingSquare = null;
            return;
        }

        Actor created = NativeSurvivors.spawn(x, y, z);
        try {
            if (stagedFacing != null && !created.face(stagedFacing.x, stagedFacing.y))
                throw new IllegalStateException("Could not set the native survivor's facing");
            if (stagedState == null && Float.isFinite(health) && !created.setHealth(health))
                throw new IllegalStateException("Could not set the native survivor's health");
            if (stagedState != null && !created.restoreState(stagedState))
                throw new IllegalStateException("Could not restore the native survivor's saved state");
            materializeVitals(created.world(), created.id(), stagedState != null);
            if (!created.restoreEquipment(stagedEquipment))
                throw new IllegalStateException("Could not claim the survivor's native inventory");
            if (sceneCulled && !created.setSceneCulled(true))
                throw new IllegalStateException("Could not hide the native survivor");
            if (initialize != null)
                initialize.accept(created);
            if (modData != null)
                NativeLua.adoptSurvivorModData(created.world(), created.id(), modData);
            if (stagedEquipment != null && stagedEquipment.length != 0) {
                if (stagedInventory != null && !stagedInventory.getItems().isEmpty())
                    throw new IllegalStateException("Cannot merge new inventory into a restored survivor body");
                discardStagedEquipment();
            } else {
                var owner = new NativeSurvivorEquipment.Owner(created.world(), created.id());
                if (stagedInventory == null) publishStagedEquipment(owner);
                else stagedInventory.publishInto(created.inventory(), () -> publishStagedEquipment(owner));
                stagedInventory = null;
                finishStagedEquipment();
            }
            actor = created;
            finishVitals();
            stagedState = null;
            stagedEquipment = null;
            stagingSquare = null;
            modData = null;
        } catch (RuntimeException | Error failure) {
            try {
                if (!created.remove())
                    failure.addSuppressed(new IllegalStateException("Native survivor cleanup was rejected"));
            } catch (RuntimeException | Error cleanup) {
                failure.addSuppressed(cleanup);
            }
            throw failure;
        }
    }

    private void discardStagedEquipment() {
        if (stagedInventory != null) stagedInventory.discard();
        stagedInventory = null;
        finishStagedEquipment();
    }

    public void removeFromWorld() {
        if (retired)
            return;
        if (actor != null && getCell() != null) {
            if (!NativeSurvivors.canChange(actor.world()))
                throw new IllegalStateException("Native survivor removal requires the simulation thread");
            State last = actor.stateOrNull();
            if (last != null) {
                lastKnownDead = last.dead() || last.health() <= 0f;
                if (!actor.remove())
                    throw new IllegalStateException("Native survivor removal was rejected");
            }
        } else if (actor == null) {
            lastKnownDead = health == 0f;
        }
        actor = null;
        discardStagedEquipment();
        modData = null;
        stagedState = null;
        stagedEquipment = null;
        stagingSquare = null;
        lastSquare = null;
        retired = true;
    }

    public void removeFromSquare() {
        if (actor != null)
            removeFromWorld();
        else
            stagingSquare = null;
    }

    public boolean isExistInTheWorld() {
        Actor current = nativeActor();
        State state = current == null ? null : current.stateOrNull();
        return state != null && state.active();
    }

    private State nativeState() {
        requireCell();
        if (actor == null)
            return null;
        State live = actor.state();
        lastKnownDead = live.dead() || live.health() <= 0f;
        return live;
    }

    @Override public float getX() { State live = nativeState(); return live == null ? x : live.x(); }
    @Override public float getY() { State live = nativeState(); return live == null ? y : live.y(); }
    @Override public float getZ() { State live = nativeState(); return live == null ? z : live.z(); }

    @Override
    public float getHealth() {
        State live = nativeState();
        return live != null ? live.health() : Float.isNaN(health) ? 1f : health;
    }

    @Override
    public boolean isDead() {
        if (getCell() == null)
            return lastKnownDead;
        if (actor == null)
            return health == 0f;
        nativeState();
        return lastKnownDead;
    }

    public void setHealth(float value) {
        requireCell();
        if (!Float.isFinite(value) || value < 0f || value > 1f)
            throw new IllegalArgumentException("Survivor health must be between zero and one");
        if (actor == null) health = value;
        else if (!actor.setHealth(value)) throw new IllegalStateException("Native survivor health change was rejected");
    }

    private void position(float x, float y, float z) {
        if (!Float.isFinite(x) || !Float.isFinite(y) || !Float.isFinite(z))
            throw new IllegalArgumentException("Survivor position must be finite");
        if (actor == null) {
            this.x = x;
            this.y = y;
            this.z = z;
            stagingSquare = null;
        } else if (!actor.teleport(x, y, z)) {
            throw new IllegalStateException("Native survivor placement requires a loaded floor");
        }
    }

    public void setForceX(float value) {
        State live = nativeState();
        position(value, live == null ? y : live.y(), live == null ? z : live.z());
    }

    public void setForceY(float value) {
        State live = nativeState();
        position(live == null ? x : live.x(), value, live == null ? z : live.z());
    }

    public float setZ(float value) {
        State live = nativeState();
        float height = Math.max(-32f, Math.min(31f, value));
        position(live == null ? x : live.x(), live == null ? y : live.y(), height);
        return getZ();
    }

    @Override
    public IsoGridSquare getCurrentSquare() {
        if (getCell() == null)
            return null;
        if (actor == null && stagingSquare != null)
            return stagingSquare.isCurrentWorld() ? stagingSquare : null;
        State live = nativeState();
        return live == null ? cell.getGridSquare((double) x, y, z) :
                cell.getGridSquare((double) live.x(), live.y(), live.z());
    }

    public void setCurrent(IsoGridSquare square) {
        requirePlacementSquare(square);
        if (actor == null)
            stagingSquare = square;
    }

    public void setSquare(IsoGridSquare square) { setCurrent(square); }
    public void setCurrentSquare(IsoGridSquare square) { setCurrent(square); }
    public void setMovingSquare(IsoGridSquare square) { setCurrent(square); }

    public void setLast(IsoGridSquare square) {
        requirePlacementSquare(square);
        lastSquare = square;
    }

    public IsoGridSquare getLastSquare() {
        return lastSquare != null && lastSquare.isCurrentWorld() ? lastSquare : null;
    }

    private void requirePlacementSquare(IsoGridSquare square) {
        IsoGridSquare current = getCurrentSquare();
        if (square == null || current == null || square.getCell() != cell ||
                square.getX() != current.getX() || square.getY() != current.getY() || square.getZ() != current.getZ())
            throw new IllegalArgumentException("Square does not match the native survivor's position");
    }

    public void pathToLocationF(float x, float y, float z) {
        getPathFindBehavior2().pathToLocationF(x, y, z);
    }

    public void pathToLocation(int x, int y, int z) { getPathFindBehavior2().pathToLocation(x, y, z); }

    public void pathToCharacter(IsoGameCharacter target) {
        getPathFindBehavior2().pathToCharacter(target);
    }

    @Override public void setMoving(boolean value) {
        if (!value) StopAllActionQueueWalking();
        super.setMoving(value);
    }

    @Override
    public float getForwardDirectionX() {
        State live = nativeState();
        return live != null ? live.forwardX() : stagedFacing == null ? 0f : stagedFacing.x;
    }

    @Override
    public float getForwardDirectionY() {
        State live = nativeState();
        return live != null ? live.forwardY() : stagedFacing == null ? 1f : stagedFacing.y;
    }

    @Override
    public IsoDirections getDir() {
        State live = nativeState();
        if (live != null)
            return IsoDirections.fromAngle(live.forwardX(), live.forwardY());
        return stagedFacing == null ? IsoDirections.S : IsoDirections.fromAngle(stagedFacing.x, stagedFacing.y);
    }

    public Vector2 getForwardDirection(Vector2 out) {
        State live = nativeState();
        if (live != null) {
            out.x = live.forwardX();
            out.y = live.forwardY();
        } else {
            out.x = stagedFacing == null ? 0f : stagedFacing.x;
            out.y = stagedFacing == null ? 1f : stagedFacing.y;
        }
        return out;
    }

    public void setForwardDirection(float x, float y) {
        requireCell();
        double length = Math.hypot(x, y);
        if (!Double.isFinite(length) || length == 0)
            throw new IllegalArgumentException("Survivor facing requires a finite nonzero vector");
        float dx = (float) (x / length);
        float dy = (float) (y / length);
        if (actor == null) stagedFacing = new Vector2(dx, dy);
        else if (!actor.face(dx, dy)) throw new IllegalStateException("Native survivor facing was rejected");
    }

    public float getDirectionAngle() {
        State live = nativeState();
        if (live != null)
            return (float) Math.toDegrees(Math.atan2(live.forwardY(), live.forwardX()));
        return stagedFacing == null ? 90f : (float) Math.toDegrees(Math.atan2(stagedFacing.y, stagedFacing.x));
    }

    public void setDirectionAngle(float degrees) {
        double radians = Math.toRadians(degrees);
        setForwardDirection((float) Math.cos(radians), (float) Math.sin(radians));
    }

    public final boolean faceLocation(float x, float y) {
        return faceLocationF(x + 0.5f, y + 0.5f);
    }

    public boolean faceLocationF(float x, float y) {
        State live = nativeState();
        float dx = x - (live == null ? this.x : live.x());
        float dy = y - (live == null ? this.y : live.y());
        if (dx != 0f || dy != 0f)
            setForwardDirection(dx, dy);
        return true;
    }

    public void faceThisObject(IsoObject object) {
        if (object != null)
            faceLocationF(object.getX(), object.getY());
    }

    public void setSceneCulled(boolean value) {
        requireCell();
        if (actor != null && !actor.setSceneCulled(value))
            throw new IllegalStateException("Native survivor visibility was rejected");
        sceneCulled = value;
    }

    public boolean isSceneCulled() { return nativeActor() == null || sceneCulled; }
}
