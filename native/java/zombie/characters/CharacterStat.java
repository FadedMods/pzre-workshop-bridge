package zombie.characters;

import java.util.LinkedHashMap;
import java.util.Map;
import pzre.bridge.NativeCharacterVitals.Stat;

public final class CharacterStat {
    public static final Map<String, CharacterStat> REGISTRY = new LinkedHashMap<>();
    public static final CharacterStat ANGER = define("Anger", 0, 1, 0, null);
    public static final CharacterStat BOREDOM = define("Boredom", 0, 100, 0, Stat.BOREDOM);
    public static final CharacterStat DISCOMFORT = define("Discomfort", 0, 100, 0, null);
    public static final CharacterStat ENDURANCE = define("Endurance", 0, 1, 1, Stat.ENDURANCE);
    public static final CharacterStat FATIGUE = define("Fatigue", 0, 1, 0, Stat.FATIGUE);
    public static final CharacterStat FITNESS = define("Fitness", -1, 1, 0, null);
    public static final CharacterStat FOOD_SICKNESS = define("FoodSickness", 0, 100, 0, Stat.FOOD_SICKNESS);
    public static final CharacterStat HUNGER = define("Hunger", 0, 1, 0, Stat.HUNGER);
    public static final CharacterStat IDLENESS = define("Idleness", 0, 1, 0, Stat.IDLENESS);
    public static final CharacterStat INTOXICATION = define("Intoxication", 0, 100, 0, Stat.INTOXICATION);
    public static final CharacterStat MORALE = define("Morale", 0, 1, 1, null);
    public static final CharacterStat NICOTINE_WITHDRAWAL = define("NicotineWithdrawal", 0, 0.51f, 0, Stat.NICOTINE);
    public static final CharacterStat PAIN = define("Pain", 0, 100, 0, Stat.PAIN);
    public static final CharacterStat PANIC = define("Panic", 0, 100, 0, Stat.PANIC);
    public static final CharacterStat POISON = define("Poison", 0, 100, 0, Stat.POISON);
    public static final CharacterStat SANITY = define("Sanity", 0, 1, 1, null);
    public static final CharacterStat SICKNESS = define("Sickness", 0, 1, 0, null);
    public static final CharacterStat STRESS = define("Stress", 0, 1, 0, Stat.STRESS);
    public static final CharacterStat TEMPERATURE = define("Temperature", 20, 40, 37, Stat.TEMPERATURE);
    public static final CharacterStat THIRST = define("Thirst", 0, 1, 0, Stat.THIRST);
    public static final CharacterStat UNHAPPINESS = define("Unhappiness", 0, 100, 0, Stat.UNHAPPINESS);
    public static final CharacterStat WETNESS = define("Wetness", 0, 100, 0, Stat.WETNESS);
    public static final CharacterStat ZOMBIE_FEVER = define("ZombieFever", 0, 100, 0, null);
    public static final CharacterStat ZOMBIE_INFECTION = define("ZombieInfection", 0, 100, 0, Stat.ZOMBIE_INFECTION);
    public static final CharacterStat[] ORDERED_STATS = REGISTRY.values().toArray(CharacterStat[]::new);

    private final String id;
    private final float minimum;
    private final float maximum;
    private final float defaultValue;
    final Stat nativeField;

    private CharacterStat(String id, float minimum, float maximum, float defaultValue, Stat nativeField) {
        this.id = id;
        this.minimum = minimum;
        this.maximum = maximum;
        this.defaultValue = defaultValue;
        this.nativeField = nativeField;
    }

    private static synchronized CharacterStat define(String id, float minimum, float maximum, float initial, Stat field) {
        if (id == null || id.isBlank() || !Float.isFinite(minimum) || !Float.isFinite(maximum) ||
                !Float.isFinite(initial) || initial < minimum || initial > maximum)
            throw new IllegalArgumentException("Invalid character stat");
        return REGISTRY.computeIfAbsent(id, key -> new CharacterStat(key, minimum, maximum, initial, field));
    }

    public static CharacterStat register(String id, float minimum, float maximum, float initial) {
        return define(id, minimum, maximum, initial, null);
    }

    public static CharacterStat getById(String id) { return REGISTRY.get(id); }
    public String getId() { return id; }
    public float getMinimumValue() { return minimum; }
    public float getMaximumValue() { return maximum; }
    public float getDefaultValue() { return defaultValue; }
    public float clamp(float value) { return Math.max(minimum, Math.min(maximum, value)); }
    public boolean isAtMinimum(float value) { return value <= minimum; }
    public boolean isAtMaximum(float value) { return value >= maximum; }
    @Override public String toString() { return id; }
}
