package zombie.characters.BodyDamage;

import pzre.bridge.NativeBodyDamage;

public enum BodyPartType {
    Hand_L, Hand_R, ForeArm_L, ForeArm_R, UpperArm_L, UpperArm_R, Torso_Upper, Torso_Lower,
    Head, Neck, Groin, UpperLeg_L, UpperLeg_R, LowerLeg_L, LowerLeg_R, Foot_L, Foot_R, MAX;

    private static final BodyPartType[] VALUES = values();

    public int index() { return ordinal(); }

    public static BodyPartType FromIndex(int index) {
        return index < 0 || index >= VALUES.length ? MAX : VALUES[index];
    }

    public static BodyPartType FromString(String name) {
        for (BodyPartType type : VALUES)
            if (type.name().equalsIgnoreCase(name)) return type;
        return MAX;
    }

    public static int ToIndex(BodyPartType type) { return type == null ? 0 : type.index(); }

    public static String ToString(BodyPartType type) {
        return type == null || type == MAX ? "Unknown Body Part" : type.name();
    }

    public static String getDisplayName(BodyPartType type) {
        return NativeBodyDamage.displayName(indexOrMax(type), false);
    }

    public static float getPainModifyer(int index) { return NativeBodyDamage.coefficient(index, 0); }
    public static float getDamageModifyer(int index) { return NativeBodyDamage.coefficient(index, 1); }
    public static float getBleedingTimeModifyer(int index) { return NativeBodyDamage.coefficient(index, 2); }
    public static float GetSkinSurface(BodyPartType type) { return NativeBodyDamage.coefficient(indexOrMax(type), 3); }
    public static float GetDistToCore(BodyPartType type) { return NativeBodyDamage.coefficient(indexOrMax(type), 4); }
    public static float GetUmbrellaMod(BodyPartType type) { return NativeBodyDamage.coefficient(indexOrMax(type), 5); }
    public static float GetMaxActionPenalty(BodyPartType type) { return NativeBodyDamage.coefficient(indexOrMax(type), 6); }
    public static float GetMaxMovementPenalty(BodyPartType type) { return NativeBodyDamage.coefficient(indexOrMax(type), 7); }

    private static int indexOrMax(BodyPartType type) { return type == null ? MAX.index() : type.index(); }
}
