package zombie.iso;

final class NativeFishing {
    static final int SOLID_FLOOR = 1;
    static final int WATER_FLOOR = 2;

    private NativeFishing() {}

    private static void dispatch(long world, int x, int y, boolean bigSplash) {
        FishSchoolManager.dispatch(world, x, y, bigSplash);
    }

    static native boolean hasSquare(long world, int x, int y, int z);
    static native int floorFlags(long world, int x, int y, int z);
    static native boolean hasChunk(long world, int x, int y);
    static native boolean canSee(long world, int x, int y, int z, int player);
    static native float lightLevel(long world, int x, int y, int z, int player);
    static native boolean chunkVisible(long world, int x, int y, int player);
    static native int waterTileCount(long world, int x, int y);
    static native void startWaterSplash(long world, int x, int y, int z, boolean bigSplash);
    static native double fishAbundance(int x, int y);
    static native double trashAbundance(int x, int y);
}
