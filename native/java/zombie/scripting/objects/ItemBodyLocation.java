package zombie.scripting.objects;

import java.util.Locale;
import java.util.Map;
import java.util.concurrent.ConcurrentHashMap;

public final class ItemBodyLocation {
    private static final Map<String, ItemBodyLocation> locations = new ConcurrentHashMap<>();

    public static final ItemBodyLocation BOILERSUIT = register("Boilersuit");
    public static final ItemBodyLocation JACKET = register("Jacket");
    public static final ItemBodyLocation JACKET_BULKY = register("Jacket_Bulky");
    public static final ItemBodyLocation JACKET_DOWN = register("Jacket_Down");
    public static final ItemBodyLocation JACKET_HAT = register("JacketHat");
    public static final ItemBodyLocation JACKET_HAT_BULKY = register("JacketHat_Bulky");
    public static final ItemBodyLocation JACKET_SUIT = register("JacketSuit");
    public static final ItemBodyLocation JERSEY = register("Jersey");
    public static final ItemBodyLocation LEFT_WRIST = register("LeftWrist");
    public static final ItemBodyLocation NECK = register("Neck");
    public static final ItemBodyLocation NECKLACE = register("Necklace");
    public static final ItemBodyLocation NECKLACE_LONG = register("Necklace_Long");
    public static final ItemBodyLocation RIGHT_WRIST = register("RightWrist");
    public static final ItemBodyLocation SWEATER = register("Sweater");
    public static final ItemBodyLocation SWEATER_HAT = register("SweaterHat");
    public static final ItemBodyLocation TORSO_EXTRA = register("TorsoExtra");
    public static final ItemBodyLocation TORSO_EXTRA_VEST = register("TorsoExtraVest");
    public static final ItemBodyLocation TORSO_EXTRA_VEST_BULLET = register("TorsoExtraVestBullet");

    private final String id;

    private ItemBodyLocation(String id) {
        this.id = id;
    }

    public static ItemBodyLocation register(String name) {
        String id = name.toLowerCase(Locale.ROOT);
        if (!id.contains(":")) id = "base:" + id;
        return locations.computeIfAbsent(id, ItemBodyLocation::new);
    }

    @Override public String toString() {
        return id;
    }
}
