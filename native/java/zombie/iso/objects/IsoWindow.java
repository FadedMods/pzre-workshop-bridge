package zombie.iso.objects;

import pzre.bridge.NativeTraversal;
import pzre.bridge.NativeSurvivorEquipment;
import zombie.characters.IsoGameCharacter;
import zombie.iso.IsoGridSquare;
import zombie.iso.IsoObject;
import zombie.iso.SpriteDetails.IsoFlagType;
import zombie.iso.sprite.IsoSprite;

public class IsoWindow extends IsoObject {
    private final boolean north;

    public IsoWindow(IsoGridSquare square, IsoSprite sprite, boolean north) {
        super(square, sprite, false);
        this.north = north;
    }

    public boolean isNorth() { return north; }
    public boolean isPresent() { return hasStatus(NativeTraversal.PRESENT); }
    public boolean IsOpen() { return hasStatus(NativeTraversal.OPEN); }
    public boolean isOpen() { return IsOpen(); }
    public boolean isSmashed() { return hasStatus(NativeTraversal.SMASHED); }
    public boolean isLocked() { return hasStatus(NativeTraversal.LOCKED); }
    public boolean isPermaLocked() { return hasStatus(NativeTraversal.PERMANENT); }
    public boolean isBarricaded() { return hasStatus(NativeTraversal.BARRICADED); }
    public boolean isInvincible() { return hasProperty(IsoFlagType.makeWindowInvincible); }

    private boolean hasStatus(int flag) {
        var square = getSquare();
        try {
            return (NativeTraversal.windowStatus(square.nativeWorldRevision(), square.getX(), square.getY(),
                    square.getZ(), north) & flag) != 0;
        } catch (UnsatisfiedLinkError e) {
            return flag == NativeTraversal.PRESENT;
        }
    }

    public boolean canClimbThrough(IsoGameCharacter character) {
        var square = getSquare();
        var body = NativeSurvivorEquipment.owner(character);
        return body != null && body.world() == square.nativeWorldRevision() &&
                NativeTraversal.canClimb(body.world(), body.id(), square.getX(), square.getY(), square.getZ(), north);
    }

    public void ToggleWindow(IsoGameCharacter character) {
        if (character != null)
            character.toggleWindow(this);
    }

    public void smashWindow(boolean p0, boolean p1) {  }
    public void smashWindow(boolean p0) {  }
    public void smashWindow() {  }
    public void syncIsoObjectReceive(zombie.core.network.ByteBufferReader p0, zombie.core.raknet.UdpConnection p1) {  }
    public void setGlassRemoved(boolean p0) {  }

    public void addBrokenGlass(zombie.iso.IsoMovingObject p0) {  }
    public boolean isDestroyed() { return false; }
    public boolean isGlassRemoved() { return false; }
}
