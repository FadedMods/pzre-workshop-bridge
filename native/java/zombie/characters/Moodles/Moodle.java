package zombie.characters.Moodles;

import java.util.Objects;
import pzre.bridge.NativeCharacterVitals;
import pzre.bridge.NativeSurvivorEquipment;
import zombie.characters.IsoGameCharacter;
import zombie.scripting.objects.MoodleType;

public final class Moodle {
    private final MoodleType moodleType;
    private final IsoGameCharacter character;
    private int level;

    public Moodle(MoodleType type, IsoGameCharacter character) {
        this.moodleType = Objects.requireNonNull(type);
        this.character = Objects.requireNonNull(character);
    }

    public MoodleType getMoodleType() { return moodleType; }
    public int getLevel() { return level; }

    public boolean Update() {
        int next = readLevel();
        boolean changed = next != level;
        level = next;
        return changed;
    }

    private int readLevel() {
        var owner = NativeSurvivorEquipment.owner(character);
        if (owner == null) return 0;
        if (moodleType == MoodleType.DEAD) return character.isDead() ? 4 : 0;
        if (moodleType.nativeIndex() < 0) return 0;
        return Math.max(0, NativeCharacterVitals.moodle(owner.world(), owner.id(), moodleType.nativeIndex()));
    }

    public enum MoodleLevel {
        MinMoodleLevel, LowMoodleLevel, ModerateMoodleLevel, HighMoodleLevel, MaxMoodleLevel;
    }
}
