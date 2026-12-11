package pzre.bridge;

/** Access to the live actor fields used by the fork's simulation. */
public final class NativeCharacterVitals {
    public enum Stat {
        ENDURANCE, HUNGER, THIRST, FATIGUE, BOREDOM, UNHAPPINESS, PANIC, STRESS,
        IDLENESS, POISON, INTOXICATION, NICOTINE, FOOD_SICKNESS, PAIN, WETNESS, ZOMBIE_INFECTION, TEMPERATURE
    }
    public enum NutritionField { CALORIES, CARBOHYDRATES, PROTEINS, LIPIDS, WEIGHT, GAIN, GAIN_LOT, LOSS }

    private NativeCharacterVitals() {}

    public static native float read(long world, long id, int field);
    public static native boolean write(long world, long id, int field, float value);
    public static native boolean eat(long world, long id, int item, float fraction);
    public static native double readNutrition(long world, int field);
    public static native boolean writeNutrition(long world, int field, double value);
    public static native int level(long world, long id, String perk);
    public static native float xp(long world, long id, String perk);
    public static native boolean setLevel(long world, long id, String perk, int level);
    public static native boolean award(long world, long id, String perk, float amount, boolean multiplier);
    public static native int moodle(long world, long id, int moodle);
}
