package zombie.iso.sprite;

/** Bridge-provided stock surface for the PZ:RE fork (generated from stock signatures). */
public class IsoSpriteInstance {
    public float alpha = 1.0f;
    public boolean copyTargetAlpha = true;
    public boolean flip;
    public float frame;
    public float offX;
    public float offY;
    public float offZ;
    public zombie.iso.sprite.IsoSprite parentSprite;
    public float scaleX = 1.0f;
    public float scaleY = 1.0f;
    public float tintb = 1.0f;
    public float tintg = 1.0f;
    public float tintr = 1.0f;
    public IsoSpriteInstance() { }
    public IsoSpriteInstance(IsoSprite parent) { this.parentSprite = parent; }
}
