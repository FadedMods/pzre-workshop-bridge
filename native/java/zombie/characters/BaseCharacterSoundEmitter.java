package zombie.characters;

import zombie.iso.IsoObject;

/** Build 42 character-emitter surface. A zero handle means playback did not start. */
public abstract class BaseCharacterSoundEmitter {
    protected final IsoGameCharacter character;

    public BaseCharacterSoundEmitter(IsoGameCharacter character) {
        this.character = java.util.Objects.requireNonNull(character);
    }

    public abstract long playSound(String name);
    public abstract long playSound(String name, IsoObject source);
    public abstract long playSoundImpl(String name, IsoObject source);
    public abstract boolean isPlaying(long handle);
    public abstract boolean isPlaying(String name);
}
