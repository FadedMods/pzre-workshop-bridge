package zombie.iso.objects;

import zombie.characters.IsoGameCharacter;
import zombie.core.opengl.Shader;
import zombie.core.textures.ColorInfo;
import zombie.iso.IsoGridSquare;
import zombie.iso.IsoMovingObject;
import zombie.iso.IsoObject;
import zombie.iso.sprite.IsoSprite;

/** A tagged tile object that can host a fork door or window. */
public class IsoThumpable extends IsoObject {
    private final IsoDoor door;
    private final IsoWindow window;
    private boolean present;

    public IsoThumpable(IsoGridSquare square, IsoSprite sprite) {
        super(square, sprite, false);
        door = null;
        window = null;
    }

    public IsoThumpable(IsoGridSquare square, IsoSprite sprite, boolean north, boolean door) {
        super(square, sprite, false);
        this.door = door ? new IsoDoor(square, sprite, north) : null;
        this.window = door ? null : new IsoWindow(square, sprite, north);
    }

    public boolean isDoor() { return door != null && door.isPresent(); }
    public boolean isWindow() { return window != null && window.isPresent(); }
    public boolean isNorth() { return door != null ? door.isNorth() : window != null && window.isNorth(); }
    public boolean getNorth() { return isNorth(); }
    public boolean IsOpen() { return door != null ? door.IsOpen() : window != null && window.IsOpen(); }
    public boolean isBarricaded() { return door != null ? door.isBarricaded() : window != null && window.isBarricaded(); }
    public boolean couldBeOpen(IsoGameCharacter character) { return door != null && door.couldBeOpen(character); }
    public void ToggleDoor(IsoGameCharacter character) { if (door != null) door.ToggleDoor(character); }
    public boolean TestCollide(IsoMovingObject mover, IsoGridSquare from, IsoGridSquare to) { return false; }

    public void addToWorld() { present = true; }

    public void removeFromWorld() { present = false; }

    @Override public IsoGridSquare getSquare() {
        var square = super.getSquare();
        return present && square != null && square.getCell() != null ? square : null;
    }

    public void render(float x, float y, float z, ColorInfo color, boolean attachments, boolean shadows, Shader shader) {}
    public boolean canClimbThrough(IsoGameCharacter character) {
        return window != null && window.canClimbThrough(character);
    }

    public void climbThrough(IsoGameCharacter character) {
        if (window != null) character.climbThroughWindow(window);
    }

    public boolean north;
    public int getKeyId() { return 0; }
    public boolean isDestroyed() { return false; }
    public boolean isLockedByPadlock() { return false; }
    public boolean isLockedToCharacter(zombie.characters.IsoGameCharacter p0) { return false; }
}
