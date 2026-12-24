package zombie.iso.objects;

import pzre.bridge.NativeTraversal;
import pzre.bridge.NativeSurvivorEquipment;
import zombie.characters.IsoGameCharacter;
import zombie.core.opengl.Shader;
import zombie.core.textures.ColorInfo;
import zombie.iso.IsoGridSquare;
import zombie.iso.IsoMovingObject;
import zombie.iso.IsoObject;
import zombie.iso.sprite.IsoSprite;

public class IsoDoor extends IsoObject {
    private boolean curtainInside;

    public final boolean north;

    public IsoDoor(IsoGridSquare square, IsoSprite sprite, boolean north) {
        super(square, sprite, false);
        this.north = north;
    }

    public boolean isNorth() { return north; }
    public boolean getNorth() { return north; }
    public boolean isPresent() { return hasStatus(NativeTraversal.PRESENT); }
    public boolean IsOpen() { return hasStatus(NativeTraversal.OPEN); }
    public boolean isOpen() { return IsOpen(); }
    public boolean isLocked() { return hasStatus(NativeTraversal.LOCKED); }
    public boolean isBarricaded() { return hasStatus(NativeTraversal.BARRICADED); }

    private boolean hasStatus(int flag) {
        var square = getSquare();
        try {
            return (NativeTraversal.doorStatus(square.nativeWorldRevision(), square.getX(), square.getY(),
                    square.getZ(), north) & flag) != 0;
        } catch (UnsatisfiedLinkError e) {
            return flag == NativeTraversal.PRESENT;
        }
    }

    public boolean couldBeOpen(IsoGameCharacter character) {
        var square = getSquare();
        var body = NativeSurvivorEquipment.owner(character);
        return body != null && body.world() == square.nativeWorldRevision() &&
                NativeTraversal.couldOpenDoor(body.world(), body.id(), square.getX(), square.getY(),
                        square.getZ(), north);
    }

    public void ToggleDoor(IsoGameCharacter character) { ToggleDoorActual(character); }

    public boolean TestCollide(IsoMovingObject mover, IsoGridSquare from, IsoGridSquare to) { return false; }

    public void render(float x, float y, float z, ColorInfo color, boolean attachments, boolean shadows, Shader shader) {}

    public void ToggleDoorActual(IsoGameCharacter character) {
        var square = getSquare();
        var body = NativeSurvivorEquipment.owner(character);
        if (body != null && body.world() == square.nativeWorldRevision())
            NativeTraversal.toggleDoor(body.world(), body.id(), square.getX(), square.getY(), square.getZ(), north);
    }

    public zombie.iso.objects.IsoDoor HasCurtains() { return null; }
    public static int getDoubleDoorIndex(zombie.iso.IsoObject p0) { return 0; }
    public static zombie.iso.IsoObject getDoubleDoorObject(zombie.iso.IsoObject p0, int p1) { return null; }
    public zombie.iso.IsoGridSquare getSheetSquare() { return null; }
    public zombie.iso.IsoDirections getSpriteEdge(boolean p0) { return null; }
    public zombie.iso.SpriteModel getSpriteModel() { return null; }
    public boolean isCurtainOpen() { return false; }
    public boolean isDestroyed() { return false; }
}
