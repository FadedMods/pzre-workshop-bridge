package zombie.inventory.types;

import java.util.ArrayList;
import zombie.characterTextures.BloodBodyPartType;
import zombie.core.skinnedmodel.population.OutfitManager;
import zombie.inventory.InventoryItem;

/** A garment from the current fork's item definition and instance registry. */
public class Clothing extends InventoryItem {
    public Clothing(long world, int id) { super(world, id); }
    public Clothing(String fullType) { super(fullType); }

    private OutfitManager.Protection protection() {
        return OutfitManager.instance.clothingProtection(getFullType());
    }

    public float getBulletDefense() { var data = protection(); return data == null ? 0f : data.bullet(); }
    public float getBiteDefense() { var data = protection(); return data == null ? 0f : data.bite(); }
    public float getScratchDefense() { var data = protection(); return data == null ? 0f : data.scratch(); }

    public ArrayList<BloodBodyPartType> getCoveredParts() {
        var parts = new ArrayList<BloodBodyPartType>();
        var data = protection();
        if (data != null) {
            for (int index = 0; index < BloodBodyPartType.MAX.index(); index++) {
                if ((data.coverage() & (1 << index)) != 0) parts.add(BloodBodyPartType.FromIndex(index));
            }
        }
        return parts;
    }

    public boolean canBe3DRender() { return false; }
    public float getBloodlevel() { return 0; }
    public int getHolesNumber() { return 0; }
    public void updateWetness() {  }
}
