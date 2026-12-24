package zombie.core.properties;

import java.util.ArrayList;
import java.util.EnumSet;
import java.util.HashMap;
import java.util.Map;
import pzre.bridge.NativeTileProperties;
import zombie.iso.SpriteDetails.IsoFlagType;

public final class PropertyContainer {
    private final Map<String, String> values = new HashMap<>();
    private final EnumSet<IsoFlagType> flags = EnumSet.noneOf(IsoFlagType.class);

    public PropertyContainer() {}

    public static PropertyContainer forSprite(String name) {
        var properties = new PropertyContainer();
        String[] entries = NativeTileProperties.read(name);
        if (entries == null) return properties;
        for (int index = 0; index < entries.length; index += 2) {
            String key = IsoPropertyType.lookupOrDefaultStr(entries[index]);
            properties.values.put(key, entries[index + 1]);
            IsoFlagType flag = IsoFlagType.FromString(key);
            if (flag != IsoFlagType.MAX) properties.flags.add(flag);
        }
        return properties;
    }

    public static PropertyContainer forTerrain(boolean water, boolean solidFloor) {
        var properties = new PropertyContainer();
        if (water) properties.addFlag(IsoFlagType.water);
        if (solidFloor) properties.addFlag(IsoFlagType.solidfloor);
        return properties;
    }

    private void addFlag(IsoFlagType flag) {
        flags.add(flag);
        values.put(flag.name(), "");
    }

    public boolean has(IsoFlagType flag) { return flags.contains(flag); }
    public boolean has(IsoPropertyType property) { return has(property.getName()); }
    public boolean has(IsoPropertyType... properties) {
        for (var property : properties) if (has(property)) return true;
        return false;
    }
    public boolean has(String key) { return values.containsKey(key); }
    public String get(IsoPropertyType property) { return get(property.getName()); }
    public String get(String key) { return values.get(key); }
    public boolean propertyEquals(IsoPropertyType property, String value) {
        return propertyEquals(property.getName(), value);
    }
    public boolean propertyEquals(String key, String value) {
        String stored = get(key);
        if ((stored == null || stored.isEmpty()) && (value == null || value.isEmpty())) return true;
        return stored != null && stored.equalsIgnoreCase(value);
    }
    public ArrayList<IsoFlagType> getFlagsList() { return new ArrayList<>(flags); }

    public boolean containsKey(short p0) { return false; }
    public zombie.iso.IsoDirections getSlopedSurfaceDirection() { return null; }
    public int getSurface() { return 0; }
    public boolean isSurfaceOffset() { return false; }
}
