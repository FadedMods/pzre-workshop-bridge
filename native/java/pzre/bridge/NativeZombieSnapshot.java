package pzre.bridge;

final class NativeZombieSnapshot {
    private NativeZombieSnapshot() {}

    static native long stamp(long world);

    // Native ID, position, death, health, flags, outfit ID, facing vector, and outfit seed.
    static native int[] rows(long world);

    static native boolean factoryAvailable(long world);
    static native long create(long world, float x, float y, float z, float facingX, float facingY);
    static native boolean remove(long world, int id);
    static native boolean position(long world, int id, float x, float y, float z);
    static native boolean health(long world, int id, float health);
    static native boolean outfit(long world, int id, int outfit, int seed, boolean initialized);
    static native boolean facing(long world, int id, float x, float y);
    static native boolean fall(long world, int id, boolean orientationOnly, boolean enabled);
}
