package zombie.characters;

import java.util.Objects;
import pzre.bridge.NativeBodyDamage;

/** Uses the native actor's worn layers and body-part wetness. */
public final class ClothingWetness {
    private final IsoGameCharacter character;
    public boolean changed = true;

    public ClothingWetness(IsoGameCharacter character) { this.character = Objects.requireNonNull(character); }

    public void calculateExposedItems() {
        NativeBodyDamage.updateClothing(character, 0f, 0f);
        changed = false;
    }

    public void updateWetness(float wetting, float drying) {
        NativeBodyDamage.updateClothing(character, wetting, drying);
        changed = false;
    }
}
