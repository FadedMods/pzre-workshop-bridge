package zombie.core.textures;

/** RGBA values passed by the stock character render callback. */
public class ColorInfo {
    public float r, g, b, a;

    public ColorInfo() { this(1.f, 1.f, 1.f, 1.f); }

    public ColorInfo(float red, float green, float blue, float alpha) {
        set(red, green, blue, alpha);
    }

    public ColorInfo set(float red, float green, float blue, float alpha) {
        r = red;
        g = green;
        b = blue;
        a = alpha;
        return this;
    }

    public float getB() { return 0; }
    public float getG() { return 0; }
    public float getR() { return 0; }
}
