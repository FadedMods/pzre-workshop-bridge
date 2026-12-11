package zombie.iso;

/** Reads the fork's sprite stacks and published names during a native world frame. */
public final class NativeTileSprites {
    private NativeTileSprites() {}

    /** Returns the ordered sprite stack, or null if the square is unavailable. */
    public static native int[] ids(long world, int x, int y, int z);

    /** Returns the published name, or null if the world or sprite is unavailable. */
    public static native String name(long world, int id);

    static native boolean hasStairs(long world, int x, int y, int z);
    static native float apparentZ(long world, int x, int y, int z, float localX, float localY);
    static native long[] chunkGeometry(long world, int x, int y);
    static native int room(long world, int x, int y, int z);
    static native int roomBuilding(long world, int id);
    static native String roomName(long world, int id);

    public static native float[] generatorState(long world, int x, int y, int z, int sprite);
    public static native float generatorPower(long world, int x, int y, int z, int sprite);
}
