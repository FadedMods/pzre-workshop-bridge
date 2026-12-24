package zombie.characters.Moodles;

import java.util.HashMap;
import java.util.Map;
import java.util.Objects;
import zombie.characters.IsoGameCharacter;
import zombie.scripting.objects.MoodleType;

public class Moodles {
    public static final int NeutralMoodleType = 0;
    public static final int GoodMoodleType = 1;
    public static final int BadMoodleType = 2;

    private final IsoGameCharacter character;
    private final Map<MoodleType, Moodle> moodles = new HashMap<>();

    public Moodles(IsoGameCharacter character) {
        this.character = Objects.requireNonNull(character);
        for (MoodleType type : MoodleType.getRegisteredTypes())
            moodles.put(type, new Moodle(type, character));
    }

    public int getMoodleLevel(MoodleType moodle) {
        if (moodle == null) return 0;
        Moodle entry = moodles.computeIfAbsent(moodle, type -> new Moodle(type, character));
        entry.Update();
        return entry.getLevel();
    }

    public boolean isMaxMoodleLevel(MoodleType moodle) { return getMoodleLevel(moodle) == 4; }

    public int getGoodBadNeutral(MoodleType moodle) {
        return moodle == MoodleType.FOOD_EATEN ? GoodMoodleType : BadMoodleType;
    }

    public java.lang.String getMoodleDescriptionString(zombie.scripting.objects.MoodleType p0) { return null; }
    public java.lang.String getMoodleDisplayString(zombie.scripting.objects.MoodleType p0) { return null; }
}
