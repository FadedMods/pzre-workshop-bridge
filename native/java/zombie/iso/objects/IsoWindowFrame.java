package zombie.iso.objects;

import pzre.bridge.NativeTraversal;
import pzre.bridge.NativeSurvivorEquipment;
import zombie.characters.IsoGameCharacter;
import zombie.iso.IsoGridSquare;
import zombie.iso.IsoObject;
import zombie.iso.sprite.IsoSprite;

public class IsoWindowFrame extends IsoObject {
    private final boolean north;

    public IsoWindowFrame(IsoGridSquare square, IsoSprite sprite, boolean north) {
        super(square, sprite, false);
        this.north = north;
    }

    public boolean isNorth() { return north; }

    public boolean canClimbThrough(IsoGameCharacter character) {
        var square = getSquare();
        var body = NativeSurvivorEquipment.owner(character);
        return body != null && body.world() == square.nativeWorldRevision() &&
                NativeTraversal.frameClimbable(body.world(), body.id(), square.getX(), square.getY(),
                        square.getZ(), north);
    }

    public boolean hasWindow() { return false; }
}
