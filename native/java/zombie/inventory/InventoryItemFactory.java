package zombie.inventory;

import pzre.bridge.NativeItemFactory;
import zombie.inventory.types.Clothing;
import zombie.inventory.types.HandWeapon;
import zombie.inventory.types.InventoryContainer;
import zombie.inventory.types.WeaponPart;
import zombie.scripting.objects.AmmoType;

/** Creates detached items from definitions admitted by the native registry. */
public final class InventoryItemFactory {
    public InventoryItemFactory() {}

    @SuppressWarnings("unchecked")
    public static <T extends InventoryItem> T CreateItem(String type) {
        if (type == null || type.isEmpty()) return null;
        String fullType = type.indexOf('.') < 0 ? "Base." + type : type;
        // Allocate the native item only when a real container accepts it.
        return (T) switch (NativeItemFactory.definitionKind(fullType)) {
            case 0 -> new InventoryItem(fullType);
            case 1 -> new HandWeapon(fullType);
            case 2 -> new InventoryContainer(fullType);
            case 4, 13 -> new Clothing(fullType);
            case 11 -> new WeaponPart(fullType);
            default -> null;
        };
    }

    public static <T extends InventoryItem> T CreateItem(AmmoType type) {
        return type == null ? null : CreateItem(type.getItemKey());
    }
}
