package zombie.iso;

import se.krka.kahlua.vm.KahluaTable;
import zombie.core.properties.PropertyContainer;
import zombie.inventory.ItemContainer;
import zombie.iso.SpriteDetails.IsoFlagType;
import zombie.iso.sprite.IsoSprite;

public class IsoObject {
    private static final String[] stockClassNames = {
        "IsoObject", "Player", "Survivor", "Zombie", "Pushable", "WheelieBin", "WorldInventoryItem",
        "Jukebox", "Curtain", "Radio", "Television", "DeadBody", "Barbecue", "ClothingDryer",
        "ClothingWasher", "Fireplace", "Stove", "Door", "Thumpable", "IsoTrap", "IsoBrokenGlass",
        "IsoCarBatteryCharger", "IsoGenerator", "IsoCompost", "Mannequin", null, "Window",
        "Barricade", "Tree", "LightSwitch", "ZombieGiblets", "MolotovCocktail", "Fire", "Vehicle",
        "CombinationWasherDryer", "StackedWasherDryer", "Animal", "FeedingTrough", "IsoHutch",
        "IsoAnimalTrack", "ButcherHook", "IsoWindowFrame"
    };

    private final IsoGridSquare square;
    private final IsoSprite sprite;
    private final boolean terrain;

    public IsoObject() { this(null); }

    protected IsoObject(IsoGridSquare square) {
        this(square, null, false);
    }

    protected IsoObject(IsoGridSquare square, IsoSprite sprite, boolean terrain) {
        this.square = square;
        this.sprite = sprite;
        this.terrain = terrain;
    }

    public static byte factoryGetClassID(String name) {
        for (int id = 0; id < stockClassNames.length; ++id) {
            if (name.equals(stockClassNames[id]))
                return (byte) id;
        }
        return 0;
    }

    public IsoGridSquare getSquare() { return square; }
    public IsoCell getCell() { return square != null ? square.getCell() : null; }
    public float getX() { return square.getX(); }
    public float getY() { return square.getY(); }
    public float getZ() { return square.getZ(); }
    public int getWorldObjectIndex() { return -1; }
    public int getObjectIndex() { return square == null ? -1 : square.getObjects().indexOf(this); }
    public IsoSprite getSprite() { return sprite; }
    public ItemContainer getContainer() { return square == null ? null : square.containerFor(this); }
    public String getSpriteName() { return sprite == null ? null : sprite.getName(); }

    public KahluaTable getModData() {
        var square = getSquare();
        return square == null ? null : square.modDataFor(this, true);
    }

    public boolean hasModData() {
        var square = getSquare();
        var data = square == null ? null : square.modDataFor(this, false);
        return data != null && !data.isEmpty();
    }

    public boolean isGenericCraftingSurface() {
        IsoSprite tile = getSprite();
        if (tile == null) return false;
        var properties = tile.getProperties();
        String explicit = properties.get("GenericCraftingSurface");
        if ("true".equals(explicit)) return true;
        if ("false".equals(explicit) || properties.has("IsSurfaceOffset")) return false;
        String height = properties.get("Surface");
        if (height == null) return false;
        try {
            int surface = Integer.parseInt(height);
            return surface >= 24 && surface <= 47;
        } catch (NumberFormatException malformed) {
            return false;
        }
    }

    public PropertyContainer getProperties() {
        if (sprite != null) return sprite.getProperties();
        if (!terrain) return null;
        int flags = square.floorFlags();
        return PropertyContainer.forTerrain((flags & NativeFishing.WATER_FLOOR) != 0,
                (flags & NativeFishing.SOLID_FLOOR) != 0);
    }

    public boolean hasProperty(IsoFlagType property) {
        if (sprite != null) return sprite.getProperties().has(property);
        if (!terrain) return false;
        if (property == IsoFlagType.water)
            return (square.floorFlags() & NativeFishing.WATER_FLOOR) != 0;
        if (property == IsoFlagType.solidfloor)
            return (square.floorFlags() & NativeFishing.SOLID_FLOOR) != 0;
        return false;
    }
}
