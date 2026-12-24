package zombie.characters;

import java.io.IOException;
import java.nio.ByteBuffer;
import pzre.bridge.NativeLua;
import pzre.bridge.NativeZombies;
import pzre.bridge.NativeActors;
import se.krka.kahlua.vm.KahluaTable;
import zombie.ai.states.LungeState;
import zombie.core.skinnedmodel.BaseGrappleable;
import zombie.core.skinnedmodel.visual.ItemVisuals;
import zombie.inventory.types.HandWeapon;
import zombie.iso.IsoCell;
import zombie.iso.IsoDirections;
import zombie.iso.IsoGridSquare;
import zombie.iso.IsoMovingObject;
import zombie.iso.IsoObject;
import zombie.iso.IsoWorld;
import zombie.iso.Vector2;

/** A zombie owned and simulated by the native fork. */
public final class IsoZombie extends IsoGameCharacter {
    private static final int SNAPSHOT_FORMAT = 0x505a5a01;
    private final NativeZombies.Actor actor;
    private final ItemVisuals itemVisuals = new ItemVisuals();
    private String walkType;
    private boolean lunging;

    public IsoMovingObject target;
    public int speedType, strength, cognition, memory, sight, hearing;
    public float speedMod = 1.f, timeSinceSeenFlesh;
    public boolean inactive, indoorZombie, keepItReal;

    public IsoZombie(NativeZombies.Actor actor) {
        this.actor = actor;
    }

    public long nativeId() { return Integer.toUnsignedLong(actor.id()); }

    @Override public float getX() { return actor.position().x(); }
    @Override public float getY() { return actor.position().y(); }
    @Override public float getZ() { return actor.position().z(); }
    @Override public float getHealth() { return actor.position().health(); }
    @Override public boolean isDead() { return actor.position().dead(); }
    @Override public boolean isOnFloor() { return actor.isOnFloor(); }
    @Override public boolean isKnockedDown() { return actor.hasFlag(NativeZombies.KNOCKED_DOWN); }
    public boolean isCrawling() { return actor.hasFlag(NativeZombies.CRAWLING); }
    public boolean isFakeDead() { return actor.hasFlag(NativeZombies.FAKE_DEAD); }
    public boolean wasFakeDead() { return actor.hasFlag(NativeZombies.WAS_FAKE_DEAD); }
    public boolean isSkeleton() { return actor.hasFlag(NativeZombies.SKELETON); }
    public boolean isReanimatedPlayer() { return actor.hasFlag(NativeZombies.REANIMATED_PLAYER); }
    public boolean isUsingWornItems() { return actor.hasFlag(NativeZombies.USING_WORN_ITEMS); }
    public boolean isFemale() { return actor.hasFlag(NativeZombies.FEMALE); }
    public boolean isAttacking() { return actor.hasFlag(NativeZombies.ATTACKING); }
    public boolean isOnFire() { return false; }
    public short getOnlineID() { return -1; }
    public String getObjectName() { return "Zombie"; }
    public IsoDirections getForwardIsoDirection() { return actor.direction(); }
    public float setX(float value) { return actor.setCoordinate(0, value); }
    public float setY(float value) { return actor.setCoordinate(1, value); }
    public float setZ(float value) { return actor.setCoordinate(2, value); }
    public void setHealth(float value) { actor.setHealth(value); }
    @Override public KahluaTable getModData() { return actor.modData(); }
    @Override public boolean hasModData() { return !getModData().isEmpty(); }
    public BaseGrappleable getWrappedGrappleable() { return null; }
    @Override public ItemVisuals getItemVisuals() { return itemVisuals; }
    public String getWalkType() { return walkType; }
    public void setWalkType(String value) { walkType = value; }
    public int getPersistentOutfitID() { return actor.outfitId(); }
    public boolean isPersistentOutfitInit() { return getPersistentOutfitID() != 0; }
    public void setPersistentOutfitID(int outfit, boolean initialized) {
        int variant = outfit & 0xffff;
        if (outfit != 0 && (variant < 1 || variant > 500))
            throw new IllegalArgumentException("Invalid persistent zombie outfit variant");
        int seed = actor.outfitSeed();
        if (outfit != 0 && Integer.remainderUnsigned(seed, 500) + 1 != variant) seed = variant - 1;
        actor.setOutfit(outfit, seed, initialized);
    }
    @Override public IsoCell getCell() { return actor.cell(); }
    @Override public IsoGridSquare getCurrentSquare() { return actor.square(); }
    @Override public IsoGridSquare getSquare() { return getCurrentSquare(); }
    public Vector2 getForwardDirection() { return actor.facing(); }
    public void setForwardDirection(Vector2 direction) { actor.face(direction); }
    public void knockDown(boolean enabled) { actor.changeFall(false, enabled); }
    public boolean isFallOnFront() { return actor.hasFlag(NativeZombies.FALL_ON_FRONT); }
    public void setFallOnFront(boolean enabled) { actor.changeFall(true, enabled); }

    public void save(ByteBuffer output, boolean remote) throws IOException {
        if (remote || isDead() || isUsingWornItems())
            throw new IOException("Native zombie snapshot requires a living local actor with a persistent outfit");
        byte[] metadata = NativeLua.saveObjectModData(getModData());
        output.put((byte) 1).put(IsoObject.factoryGetClassID(getObjectName()));
        output.putInt(SNAPSHOT_FORMAT).putFloat(getHealth()).putInt(getPersistentOutfitID());
        output.putInt(actor.outfitSeed()).putInt(metadata.length).put(metadata);
    }

    public void load(ByteBuffer input, int worldVersion, boolean remote) throws IOException {
        ByteBuffer snapshot = input.duplicate().order(input.order());
        if (remote || worldVersion != IsoWorld.getWorldVersion() || snapshot.remaining() < 20 ||
            snapshot.getInt() != SNAPSHOT_FORMAT)
            throw new IOException("Unsupported native zombie snapshot");
        float health = snapshot.getFloat();
        int outfit = snapshot.getInt();
        int seed = snapshot.getInt();
        int length = snapshot.getInt();
        if (!Float.isFinite(health) || health <= 0 || length < 0 || length > snapshot.remaining() ||
            (outfit != 0 && (outfit & 0xffff) != Integer.remainderUnsigned(seed, 500) + 1))
            throw new IOException("Invalid native zombie snapshot");
        byte[] metadata = new byte[length];
        snapshot.get(metadata);
        actor.setHealth(health);
        actor.setOutfit(outfit, seed, outfit != 0);
        actor.restoreModData(metadata);
        actor.restoreMembership();
        input.position(snapshot.position());
    }

    /** Publishes the target selected during the completed native update. */
    public void update() {
        IsoPlayer player = NativeActors.playerInstance();
        if (player != null && actor.hasFlag(NativeZombies.TARGETS_LOCAL_PLAYER)) target = player;
        else if (target == player) target = null;
        boolean wasLunging = lunging;
        lunging = actor.hasFlag(NativeZombies.LUNGING);
        if (lunging) LungeState.instance().execute(this);
        else if (wasLunging) LungeState.instance().exit(this);
    }

    public IsoMovingObject getTarget() { return target; }

    public void setTarget(IsoMovingObject value) { target = value; }

    public boolean isTargetVisible() {
        if (!(getTarget() instanceof IsoPlayer player) || player.getIndex() < 0) return false;
        IsoGridSquare square = getCurrentSquare();
        return square != null && square.isCouldSee(player.getIndex());
    }

    public boolean getShouldAttack() {
        return actor.wasAliveInCompletedFrame() && target instanceof IsoGameCharacter character && !character.isDead();
    }

    public void spottedNew(IsoMovingObject candidate, boolean forced) { spotted(candidate); }

    public void spottedOld(IsoMovingObject candidate, boolean forced) { spotted(candidate); }

    private void spotted(IsoMovingObject candidate) {
        if (candidate instanceof IsoGameCharacter character && !character.isDead() &&
                (!(character instanceof IsoPlayer player) || !player.isGhostMode()))
            setTarget(candidate);
    }

    public boolean permitsSpotting(IsoPlayer candidate) {
        IsoMovingObject previous = target;
        try {
            target = null;
            spottedNew(candidate, false);
            return target == candidate && getShouldAttack();
        } finally {
            target = previous;
        }
    }

    @Override
    public float Hit(HandWeapon weapon, IsoGameCharacter attacker, float damage, boolean ignoreDamage,
                     float rangeFactor, boolean replicated) {
        if (weapon == null || attacker == null) return 0.f;
        return actor.hit(weapon, attacker, damage, ignoreDamage, rangeFactor);
    }

    public void onKilled(IsoGameCharacter killer, HandWeapon weapon, boolean damage) {}

    public void removeFromWorld() {
        var cell = getCell();
        if (cell != null) cell.nativeZombies().detach(this);
    }

    public int getScreenProperX(int p0) { return 0; }
    public int getScreenProperY(int p0) { return 0; }
    public zombie.iso.IsoGridSquare getHeadSquare(zombie.characters.IsoPlayer p0) { return null; }
    public boolean couldSeeHeadSquare(zombie.characters.IsoPlayer p0) { return false; }

    public boolean isReanimatedForGrappleOnly() { return false; }
}
