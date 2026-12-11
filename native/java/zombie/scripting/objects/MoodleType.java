package zombie.scripting.objects;

import java.util.LinkedHashMap;
import java.util.List;
import java.util.Locale;
import java.util.Map;

public final class MoodleType {
    private static final Map<String, MoodleType> types = new LinkedHashMap<>();

    public static final MoodleType ENDURANCE = define("Endurance", 0);
    public static final MoodleType TIRED = define("Tired", 1);
    public static final MoodleType HUNGRY = define("Hungry", 2);
    public static final MoodleType PANIC = define("Panic", 3);
    public static final MoodleType SICK = define("Sick", 4);
    public static final MoodleType BORED = define("Bored", 5);
    public static final MoodleType UNHAPPY = define("Unhappy", 6);
    public static final MoodleType BLEEDING = define("Bleeding", 7);
    public static final MoodleType WET = define("Wet", 8);
    public static final MoodleType HAS_A_COLD = define("HasACold", 9);
    public static final MoodleType ANGRY = define("Angry", -1);
    public static final MoodleType STRESS = define("Stress", 10);
    public static final MoodleType THIRST = define("Thirst", 11);
    public static final MoodleType INJURED = define("Injured", 12);
    public static final MoodleType PAIN = define("Pain", 13);
    public static final MoodleType HEAVY_LOAD = define("HeavyLoad", 14);
    public static final MoodleType DRUNK = define("Drunk", 15);
    public static final MoodleType DEAD = define("Dead", -1);
    public static final MoodleType ZOMBIE = define("Zombie", -1);
    public static final MoodleType HYPERTHERMIA = define("Hyperthermia", 16);
    public static final MoodleType HYPOTHERMIA = define("Hypothermia", 17);
    public static final MoodleType WINDCHILL = define("Windchill", 18);
    public static final MoodleType CANT_SPRINT = define("CantSprint", -1);
    public static final MoodleType UNCOMFORTABLE = define("Uncomfortable", -1);
    public static final MoodleType NOXIOUS_SMELL = define("NoxiousSmell", 19);
    public static final MoodleType FOOD_EATEN = define("FoodEaten", 20);

    private final String id;
    private final String translationName;
    private final int nativeIndex;

    private MoodleType(String id, String translationName, int nativeIndex) {
        this.id = id;
        this.translationName = translationName;
        this.nativeIndex = nativeIndex;
    }

    private static synchronized MoodleType define(String name, int nativeIndex) {
        String id = name.toLowerCase(Locale.ROOT);
        if (!id.contains(":")) id = "base:" + id;
        return types.computeIfAbsent(id, key -> new MoodleType(key, name, nativeIndex));
    }

    public static MoodleType register(String name) { return define(name, -1); }
    public static synchronized List<MoodleType> getRegisteredTypes() { return List.copyOf(types.values()); }
    public String getTranslationName() { return translationName; }
    public int nativeIndex() { return nativeIndex; }
    @Override public String toString() { return id; }
}
