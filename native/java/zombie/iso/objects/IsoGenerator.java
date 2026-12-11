package zombie.iso.objects;

import java.text.DecimalFormat;
import zombie.iso.IsoGridSquare;
import zombie.iso.IsoObject;
import zombie.iso.NativeTileSprites;
import zombie.iso.sprite.IsoSprite;

/** A placed generator backed by the fork's generator registry. */
public class IsoGenerator extends IsoObject {
    private static final float MAX_FUEL = 10f;
    private static final String SPRITE_PREFIX = "appliances_misc_01_";

    public IsoGenerator() { super(); }

    private IsoGenerator(IsoGridSquare square, IsoSprite sprite) {
        super(square, sprite, false);
    }

    public static IsoGenerator forTile(IsoGridSquare square, IsoSprite sprite) {
        String name = sprite.getName();
        if (name == null || !name.startsWith(SPRITE_PREFIX)) return null;
        var generator = new IsoGenerator(square, sprite);
        return generator.nativeState() == null ? null : generator;
    }

    public void update() { requireState(); }

    private float[] nativeState() {
        var square = getSquare();
        return square == null ? null : NativeTileSprites.generatorState(square.nativeWorldRevision(),
                square.getX(), square.getY(), square.getZ(), getSprite().getID());
    }

    private float[] requireState() {
        float[] state = nativeState();
        if (state == null) throw new IllegalStateException("Generator is outside the active native world");
        return state;
    }

    public String getObjectName() { return "IsoGenerator"; }
    public float getFuel() { return requireState()[0]; }
    public float getFuelPercentage() { return 100f * getFuel() / MAX_FUEL; }
    public float getMaxFuel() { return MAX_FUEL; }
    public int getCondition() { return (int) requireState()[1]; }
    public boolean isActivated() { return requireState()[2] != 0; }
    public boolean isConnected() { return requireState()[3] != 0; }

    public float getTotalPowerUsing() {
        var square = getSquare();
        if (square == null) throw new IllegalStateException("Generator is outside the active native world");
        float use = NativeTileSprites.generatorPower(square.nativeWorldRevision(), square.getX(), square.getY(),
                square.getZ(), getSprite().getID());
        if (!Float.isFinite(use)) throw new IllegalStateException("Generator is outside the active native world");
        return use;
    }

    public String getTotalPowerUsingString() { return new DecimalFormat("#.#### L/h").format(getTotalPowerUsing()); }
}
