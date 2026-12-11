package zombie.characters;

import java.util.Objects;

/** Reconciles the local Java view with the clothing state owned by the fork. */
public final class ClothingWetnessSync {
    private final IsoPlayer player;

    public ClothingWetnessSync(IsoPlayer player) { this.player = Objects.requireNonNull(player); }

    public void update() { player.getClothingWetness().calculateExposedItems(); }
}
