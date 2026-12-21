package zombie.characters;

import java.util.HashMap;
import java.util.Map;
import pzre.bridge.NativeSurvivorEquipment;
import pzre.bridge.NativeWeapons;
import zombie.iso.IsoObject;

/** Local actor sounds. The native actor path is currently available on ef4 only. */
public final class CharacterSoundEmitter extends BaseCharacterSoundEmitter {
    private final Map<Long,String> voices = new HashMap<>();
    public CharacterSoundEmitter(IsoGameCharacter actor) { super(actor); }
    @Override public long playSound(String name) { return playSoundImpl(name, null); }
    public long playSound(String name, boolean ignored) { return playSoundImpl(name, null); }
    @Override public long playSound(String name, IsoObject source) { return playSoundImpl(name, source); }
    @Override public long playSoundImpl(String name, IsoObject source) {
        if (name == null || name.isEmpty() || !NativeWeapons.hasNativeDefinitions()) return 0;
        var owner = NativeSurvivorEquipment.owner(character);
        if (owner == null) return 0;
        long handle = NativeWeapons.playActorSound(owner.world(), owner.id(), name);
        if (handle != 0) {
            voices.keySet().removeIf(id -> !NativeWeapons.actorVoiceActive(id));
            voices.put(handle, name);
        }
        return handle;
    }
    @Override public boolean isPlaying(long handle) {
        return voices.containsKey(handle) && NativeWeapons.actorVoiceActive(handle);
    }
    @Override public boolean isPlaying(String name) {
        return name != null && voices.entrySet().stream().anyMatch(
                e -> name.equals(e.getValue()) && NativeWeapons.actorVoiceActive(e.getKey()));
    }
}
