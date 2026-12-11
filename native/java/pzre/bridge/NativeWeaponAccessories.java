package pzre.bridge;

/** Physical firearm parts stored in the fork's item and container registries. */
public final class NativeWeaponAccessories {
    public static final String SUPPRESSOR = "Suppressor";
    public static final String GUN_LIGHT = "GunLight";
    public static final String GUN_LIGHT_TYPE = "Base.GunLight";
    public static final int SUPPRESSOR_SLOT = 0;
    public static final int LIGHT_SLOT = 1;

    private NativeWeaponAccessories() {}

    public static int slot(String slot) {
        if (SUPPRESSOR.equals(slot)) return SUPPRESSOR_SLOT;
        if (GUN_LIGHT.equals(slot)) return LIGHT_SLOT;
        return -1;
    }

    public static String additionalSlot(String fullType) {
        if (GUN_LIGHT_TYPE.equals(fullType)) return GUN_LIGHT;
        if ("EchoesOfHumanity.Silencer".equals(fullType) || "EchoesOfHumanity.MetalPipeSilencer".equals(fullType))
            return SUPPRESSOR;
        return null;
    }

    public static native int mounted(long world, int firearm, int slot);
    public static native int socket(long world, long actor, int firearm, String fullType);
    public static native int readCharge(long world, int part);
    public static native boolean writeCharge(long world, int part, int uses);
    public static native boolean lightActive(long world, int part);
    public static native boolean setLightActive(long world, int part, boolean active);
    public static native boolean emitNoise(long world, int x, int y, int z, int radius, int volume);
}
