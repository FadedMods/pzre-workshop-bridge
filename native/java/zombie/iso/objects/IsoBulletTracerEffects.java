package zombie.iso.objects;

import zombie.characters.IsoGameCharacter;
import zombie.iso.IsoGridSquare;
import zombie.scripting.objects.AmmoType;

/** Tracer effects spawned by ballistics mods. */
public final class IsoBulletTracerEffects {
    private final java.util.ArrayList<Effect> effects = new java.util.ArrayList<>();
    public static final class Effect {
        public long start;
        public long end;
        public void render() {}
    }

    public static void load(AmmoType ammo) {}

    public Effect createEffect(IsoGameCharacter character) { return new Effect(); }

    public Effect addEffect(IsoGameCharacter character, float range) { return new Effect(); }

    public Effect addEffect(IsoGameCharacter character, float x, float y, float z, float range, IsoGridSquare square) {
        return new Effect();
    }

    public void render() {}

    private static final IsoBulletTracerEffects INSTANCE = new IsoBulletTracerEffects();
    public static zombie.iso.objects.IsoBulletTracerEffects getInstance() { return INSTANCE; }
}
