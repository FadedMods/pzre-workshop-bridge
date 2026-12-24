package zombie.characters;

import java.util.IdentityHashMap;
import pzre.bridge.NativeCharacterVitals;
import pzre.bridge.NativeSurvivorEquipment;

public class Stats {
    private final java.util.Map<CharacterStat, Float> stats = new java.util.HashMap<>();

    private final IsoGameCharacter character;
    private final IdentityHashMap<CharacterStat, Float> staged = new IdentityHashMap<>();

    public Stats() { this(null); }
    Stats(IsoGameCharacter character) { this.character = character; }

    public float get(CharacterStat stat) {
        var owner = NativeSurvivorEquipment.owner(character);
        if (stat.nativeField == null && character != null) {
            Object value = character.getModData().rawget(saveKey(stat));
            return value instanceof Number number ? number.floatValue() : stat.getDefaultValue();
        }
        if (owner == null) return staged.getOrDefault(stat, stat.getDefaultValue());
        float value = NativeCharacterVitals.read(owner.world(), owner.id(), stat.nativeField.ordinal());
        if (!Float.isFinite(value)) throw new IllegalStateException("Vitals require the current native character frame");
        return value;
    }

    public boolean set(CharacterStat stat, float value) {
        if (!Float.isFinite(value) || stat == CharacterStat.TEMPERATURE) return false;
        float old = get(stat);
        float next = stat.clamp(value);
        if (old == next) return false;
        if (stat.nativeField == null && character != null) {
            character.getModData().rawset(saveKey(stat), next == stat.getDefaultValue() ? null : (double) next);
            return true;
        }
        var owner = NativeSurvivorEquipment.owner(character);
        if (owner != null) return NativeCharacterVitals.write(owner.world(), owner.id(), stat.nativeField.ordinal(), next);
        staged.put(stat, next);
        return true;
    }

    void materialize(long world, long id, boolean restored) {
        if (!restored) {
            for (var value : staged.entrySet()) {
                var stat = value.getKey();
                if (stat.nativeField != null &&
                        !NativeCharacterVitals.write(world, id, stat.nativeField.ordinal(), value.getValue()))
                    throw new IllegalStateException("Could not apply the survivor's initial vitals");
            }
        }
    }

    void finishMaterialize() { staged.clear(); }

    private static String saveKey(CharacterStat stat) { return "__pzre.characterStats." + stat.getId(); }
    public boolean add(CharacterStat stat, float value) { return set(stat, get(stat) + value); }
    public boolean remove(CharacterStat stat, float value) { return set(stat, get(stat) - value); }
    public boolean reset(CharacterStat stat) { return set(stat, stat.getDefaultValue()); }
    public boolean isAtMinimum(CharacterStat stat) { return stat.isAtMinimum(get(stat)); }
    public boolean isAtMaximum(CharacterStat stat) { return stat.isAtMaximum(get(stat)); }
    public boolean isAboveMinimum(CharacterStat stat) { return get(stat) > stat.getMinimumValue(); }
}
