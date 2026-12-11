package zombie.scripting.objects;

import java.util.Locale;
import java.util.Map;
import java.util.Optional;
import java.util.concurrent.ConcurrentHashMap;

/** Registered ammunition identities carried by native firearm and magazine definitions. */
public class AmmoType {
    private static final Map<String, AmmoType> byItem = new ConcurrentHashMap<>();
    public static final AmmoType BULLETS_3030 = base("bullets_3030", "3030Bullets");
    public static final AmmoType BULLETS_308 = base("bullets_308", "308Bullets");
    public static final AmmoType BULLETS_357 = base("bullets_357", "Bullets357");
    public static final AmmoType BULLETS_38 = base("bullets_38", "Bullets38");
    public static final AmmoType BULLETS_44 = base("bullets_44", "Bullets44");
    public static final AmmoType BULLETS_45 = base("bullets_45", "Bullets45");
    public static final AmmoType BULLETS_556 = base("bullets_556", "556Bullets");
    public static final AmmoType BULLETS_9MM = base("bullets_9mm", "Bullets9mm");
    public static final AmmoType CAP_GUN_CAP = base("cap_gun_cap", "CapGunCap");
    public static final AmmoType SHOTGUN_SHELLS = base("shotgun_shells", "ShotgunShells");

    private final String location;
    private final String itemKey;
    private final String translationName;

    private AmmoType(String location, String itemKey, String translationName) {
        this.location = location;
        this.itemKey = itemKey;
        this.translationName = translationName;
    }

    public String getItemKey() { return itemKey; }
    public String getTranslationName() { return translationName; }
    @Override public String toString() { return location; }

    public static Optional<AmmoType> getByItemKey(String itemKey) {
        return Optional.ofNullable(itemKey == null ? null : byItem.get(itemKey));
    }

    public static AmmoType fromNativeItemKey(String itemKey) {
        if (itemKey == null || itemKey.isEmpty()) return null;
        return byItem.computeIfAbsent(itemKey, key -> new AmmoType(
                key.replace('.', ':').toLowerCase(Locale.ROOT), key, key));
    }

    private static AmmoType base(String name, String item) {
        String key = "Base." + item;
        var value = new AmmoType("base:" + name, key, name);
        byItem.put(key, value);
        return value;
    }
}
