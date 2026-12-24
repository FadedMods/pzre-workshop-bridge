package zombie.iso.sprite;

/** Bridge-provided stock surface for the PZ:RE fork (generated from stock signatures). */
public class IsoSpriteManager {
    public IsoSpriteManager() { }

    public static zombie.iso.sprite.IsoSpriteManager instance = new IsoSpriteManager();
    public java.util.HashMap namedMap = new java.util.HashMap();
    public java.util.Map getNamedMap() { return namedMap; }
    public zombie.iso.sprite.IsoSprite getSprite(java.lang.String p0) {
        return (zombie.iso.sprite.IsoSprite) namedMap.get(p0);
    }
}
