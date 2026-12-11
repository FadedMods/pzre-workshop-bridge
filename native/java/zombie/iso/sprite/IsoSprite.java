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
    private String name;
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
        if (name == null) name = NativeTileSprites.name(world, id);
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
}
