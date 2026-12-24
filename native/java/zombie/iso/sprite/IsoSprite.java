package zombie.iso.sprite;

import zombie.core.properties.PropertyContainer;
import zombie.core.textures.Texture;
import zombie.iso.IsoDirections;
import zombie.iso.IsoObject;
import zombie.iso.NativeTileSprites;
import zombie.iso.SpriteDetails.IsoFlagType;

public final class IsoSprite {
    private final long world;
    private final int id;
    public String name;
    private PropertyContainer properties;
    private Texture texture;
    public boolean solidfloor;
    public boolean cutN;
    public boolean cutW;

    public IsoSprite(long world, int id) {
        this.world = world;
        this.id = id;
        getProperties();
    }

    public int getID() { return id; }

    public String getName() {
        if (name == null) {
            name = NativeTileSprites.name(world, id);
            if (name != null) {
                int us = name.lastIndexOf('_');
                if (us > 0 && us + 1 < name.length()) {
                    tilesetName = name.substring(0, us);
                    try {
                        tileSheetIndex = Integer.parseInt(name.substring(us + 1));
                    } catch (NumberFormatException ignored) {}
                }
            }
        }
        return name;
    }

    /** Native world tiles refer to one baked atlas region per sprite ID. */
    public synchronized Texture getTextureForCurrentFrame(IsoDirections direction) {
        if (texture == null) {
            String tile = getName();
            if (tile != null)
                texture = Texture.townSprite(id, tile);
        }
        return texture;
    }

    public Texture getTextureForCurrentFrame(IsoDirections direction, IsoObject object) {
        return getTextureForCurrentFrame(direction);
    }

    public Texture getTextureForFrame(int frame, IsoDirections direction) {
        return frame == 0 ? getTextureForCurrentFrame(direction) : null;
    }

    public int getFrameCount() {
        return getTextureForCurrentFrame(null) == null ? 0 : 1;
    }

    public PropertyContainer getProperties() {
        if (properties != null) return properties;
        String tile = getName();
        if (tile == null) return new PropertyContainer();
        properties = PropertyContainer.forSprite(tile);
        solidfloor = properties.has(IsoFlagType.solidfloor);
        cutN = properties.has(IsoFlagType.cutN);
        cutW = properties.has(IsoFlagType.cutW);
        return properties;
    }

    public zombie.iso.sprite.IsoSpriteInstance def = new IsoSpriteInstance(this);
    public zombie.core.skinnedmodel.ModelManager.ModelSlot modelSlot;
    public byte renderLayer;
    public short soffX;
    public short soffY;
    public zombie.iso.SpriteModel spriteModel;
    public int tileSheetIndex;
    public java.lang.String tilesetName;
    public zombie.core.textures.ColorInfo tintMod = new zombie.core.textures.ColorInfo(1f, 1f, 1f, 1f);
    public static zombie.iso.sprite.IsoSprite CreateSprite(zombie.iso.sprite.IsoSpriteManager p0) { return null; }
    public void LoadFramesPageSimple(java.lang.String p0, java.lang.String p1, java.lang.String p2, java.lang.String p3) {  }
    public zombie.iso.sprite.IsoSprite getSnowSprite() { return null; }
    public static zombie.iso.sprite.IsoSprite getSprite(zombie.iso.sprite.IsoSpriteManager p0, zombie.iso.sprite.IsoSprite p1, int p2) { return null; }
    public zombie.core.textures.Texture getTextureForFrame(int p0, zombie.iso.IsoDirections p1, boolean p2) { return getTextureForFrame(p0, p1); }
    public zombie.iso.SpriteDetails.IsoObjectType getTileType() {
        PropertyContainer props = getProperties();
        if (props != null) {
            if (props.has(IsoFlagType.doorN)) return zombie.iso.SpriteDetails.IsoObjectType.doorN;
            if (props.has(IsoFlagType.doorW)) return zombie.iso.SpriteDetails.IsoObjectType.doorW;
            if (props.has(IsoFlagType.WindowN) || props.has("windowFN")) return zombie.iso.SpriteDetails.IsoObjectType.windowFN;
            if (props.has(IsoFlagType.WindowW) || props.has("windowFW")) return zombie.iso.SpriteDetails.IsoObjectType.windowFW;
            if (props.has(IsoFlagType.WallN) || props.has(IsoFlagType.WallW) || props.has(IsoFlagType.WallNW))
                return zombie.iso.SpriteDetails.IsoObjectType.wall;
            if (props.has("IsCurtainN") || props.has("CurtainN")) return zombie.iso.SpriteDetails.IsoObjectType.curtainN;
            if (props.has("IsCurtainS") || props.has("CurtainS")) return zombie.iso.SpriteDetails.IsoObjectType.curtainS;
            if (props.has("IsCurtainW") || props.has("CurtainW")) return zombie.iso.SpriteDetails.IsoObjectType.curtainW;
            if (props.has("IsCurtainE") || props.has("CurtainE")) return zombie.iso.SpriteDetails.IsoObjectType.curtainE;
            if (props.has("tree") || (name != null && name.startsWith("e_american"))) return zombie.iso.SpriteDetails.IsoObjectType.tree;
        }
        return zombie.iso.SpriteDetails.IsoObjectType.normal;
    }
    public zombie.iso.SpriteDetails.IsoObjectType getType() { return getTileType(); }
    public boolean hasActiveModel() { return false; }
    public boolean hasAnimation() { return false; }
}
