package zombie.inventory.types;

import zombie.characters.IsoGameCharacter;
import zombie.inventory.InventoryItem;

/** Stock weapon names mapped to the fork's loaded weapon kinds and hand assignments. */
public enum WeaponType {
    UNARMED("", false), TWO_HANDED("2handed", false), ONE_HANDED("1handed", false),
    HEAVY("heavy", false), KNIFE("knife", false), SPEAR("spear", false),
    HANDGUN("handgun", true), FIREARM("firearm", true), THROWING("throwing", true), CHAINSAW("chainsaw", false);

    private final String type;
    private final boolean ranged;

    WeaponType(String type, boolean ranged) {
        this.type = type;
        this.ranged = ranged;
    }

    public String getType() { return type; }
    public boolean isRanged() { return ranged; }
    public boolean isCanMiss() { return !ranged; }

    public static WeaponType getWeaponType(HandWeapon weapon) {
        if (weapon == null || weapon.getFullType().equals("Base.BareHands")) return UNARMED;
        return switch (weapon.nativeWeaponKind()) {
            case 1 -> TWO_HANDED;
            case 2 -> HEAVY;
            case 3 -> KNIFE;
            case 4 -> SPEAR;
            case 5 -> HANDGUN;
            case 6 -> FIREARM;
            case 7 -> THROWING;
            case 8 -> CHAINSAW;
            default -> ONE_HANDED;
        };
    }

    public static WeaponType getWeaponType(IsoGameCharacter character) {
        return character == null ? null : getWeaponType(character, character.getPrimaryHandItem(),
                character.getSecondaryHandItem());
    }

    public static WeaponType getWeaponType(IsoGameCharacter character, InventoryItem primary, InventoryItem secondary) {
        if (character == null) return null;
        if (!(primary instanceof HandWeapon weapon)) return UNARMED;
        WeaponType kind = getWeaponType(weapon);
        if (primary == secondary) return kind;
        return switch (kind) {
            case TWO_HANDED, SPEAR, CHAINSAW -> ONE_HANDED;
            case FIREARM -> HANDGUN;
            default -> kind;
        };
    }
}
