package zombie.core;

/** Model color components carried by the compatibility layer. */
public final class ImmutableColor {
    public static final ImmutableColor white = new ImmutableColor(1f, 1f, 1f);

    public final float r;
    public final float g;
    public final float b;
    public final float a;

    public ImmutableColor(ImmutableColor color) {
        r = color == null ? 0f : color.r;
        g = color == null ? 0f : color.g;
        b = color == null ? 0f : color.b;
        a = color == null ? 1f : color.a;
    }

    public ImmutableColor(float red, float green, float blue) {
        r = clamp(red);
        g = clamp(green);
        b = clamp(blue);
        a = 1f;
    }

    public ImmutableColor(float red, float green, float blue, float alpha) {
        r = Math.min(1f, red);
        g = Math.min(1f, green);
        b = Math.min(1f, blue);
        a = Math.min(1f, alpha);
    }

    public float getRedFloat() { return r; }
    public float getGreenFloat() { return g; }
    public float getBlueFloat() { return b; }
    public float getAlphaFloat() { return a; }

    @Override
    public boolean equals(Object other) {
        return other instanceof ImmutableColor color && color.r == r && color.g == g && color.b == b && color.a == a;
    }

    @Override
    public int hashCode() { return (int) (r + g + b + a) * 255; }

    private static float clamp(float value) {
        if (value < 0f)
            return 0f;
        return value > 1f ? 1f : value;
    }
}
