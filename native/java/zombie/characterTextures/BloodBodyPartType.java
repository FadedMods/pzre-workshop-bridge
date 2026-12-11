package zombie.characterTextures;

import pzre.bridge.NativeBodyDamage;

public enum BloodBodyPartType {
    Hand_L, Hand_R, ForeArm_L, ForeArm_R, UpperArm_L, UpperArm_R, Torso_Upper, Torso_Lower,
    Head, Neck, Groin, UpperLeg_L, UpperLeg_R, LowerLeg_L, LowerLeg_R, Foot_L, Foot_R, Back, MAX;

    private static final BloodBodyPartType[] VALUES = values();

    public int index() { return ordinal(); }

    public static BloodBodyPartType FromIndex(int index) {
        return index < 0 || index >= VALUES.length ? MAX : VALUES[index];
    }

    public static int ToIndex(BloodBodyPartType type) { return type == null ? 0 : type.index(); }

    public static BloodBodyPartType FromString(String name) {
        for (BloodBodyPartType type : VALUES)
            if (type.name().equals(name)) return type;
        return MAX;
    }

    public String getDisplayName() { return NativeBodyDamage.displayName(index(), true); }
}
