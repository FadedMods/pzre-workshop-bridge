package zombie.scripting.objects;

public enum WeaponReloadType {
    NONE(""), BOLT_ACTION("boltaction"), BOLT_ACTION_NO_MAG("boltactionnomag"),
    DOUBLE_BARREL_SHOTGUN("doublebarrelshotgun"), DOUBLE_BARREL_SHOTGUN_SAWN("doublebarrelshotgunsawn"),
    HANDGUN("handgun"), LEVER_ACTION("leveraction"), REVOLVER("revolver"), SHOTGUN("shotgun");

    private final String id;
    WeaponReloadType(String id) { this.id = id; }
    @Override public String toString() { return id; }

    public static WeaponReloadType fromValue(String id) {
        for (WeaponReloadType type : values()) {
            if (type.id.equals(id)) return type;
        }
        return NONE;
    }

    public static WeaponReloadType fromNativeCode(int code) {
        return switch (code) {
            case 1 -> HANDGUN;
            case 2 -> REVOLVER;
            case 3 -> SHOTGUN;
            case 4 -> BOLT_ACTION;
            case 5 -> BOLT_ACTION_NO_MAG;
            case 6 -> LEVER_ACTION;
            case 7 -> DOUBLE_BARREL_SHOTGUN;
            case 8 -> DOUBLE_BARREL_SHOTGUN_SAWN;
            default -> NONE;
        };
    }
}
