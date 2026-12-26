package zombie.iso.objects;

import zombie.characters.IsoGameCharacter;
import zombie.core.skinnedmodel.visual.ItemVisuals;
import zombie.iso.IsoGridSquare;
import zombie.iso.IsoObject;

/** A corpse the vehicle trailer and cargo mods can record. */
public class IsoDeadBody extends IsoObject {
    private final IsoGameCharacter killed;
    private final ItemVisuals itemVisuals = new ItemVisuals();

    public IsoDeadBody() { this(null, false, false); }

    public IsoDeadBody(IsoGridSquare square) {
        super(square);
        killed = null;
    }

    public IsoDeadBody(IsoGameCharacter character, boolean skeleton, boolean ragdoll) {
        killed = character;
        if (character != null)
            character.getInventory();
    }

    public IsoGameCharacter getKilledCharacter() { return killed; }

    public ItemVisuals getItemVisuals() { return itemVisuals; }

    public void getItemVisuals(ItemVisuals out) {
        if (out != null) {
            out.clear();
            out.addAll(itemVisuals);
        }
    }

    public void setFakeDead(boolean fake) {}

    public float getAngle() { return 0; }
    public boolean isAnimal() { return false; }
}
