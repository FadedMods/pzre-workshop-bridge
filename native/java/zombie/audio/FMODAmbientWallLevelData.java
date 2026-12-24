package zombie.audio;

/** Bridge-provided stock surface for the PZ:RE fork (generated from stock signatures). */
public class FMODAmbientWallLevelData extends zombie.util.PooledObject {
    private static final zombie.util.Pool<?> s_levelDataPool = null;
    private static final zombie.util.Pool<?> s_wallPool = null;
    public zombie.iso.IsoChunkLevel chunkLevel;
    public final java.util.ArrayList<?> walls = null;
    public boolean dirty;
    static {};
    public FMODAmbientWallLevelData() { }
    public zombie.audio.FMODAmbientWallLevelData init(zombie.iso.IsoChunkLevel p0) { return null; }
    public void checkDirty() {  }
    public void recreate() {  }
    public boolean shouldAddNorth(zombie.iso.IsoGridSquare p0) { return false; }
    public static boolean passesSoundNorth(zombie.iso.IsoGridSquare p0, boolean p1) { return false; }
    public boolean shouldAddWest(zombie.iso.IsoGridSquare p0) { return false; }
    public static boolean passesSoundWest(zombie.iso.IsoGridSquare p0, boolean p1) { return false; }
    public static boolean isOutside(zombie.iso.IsoGridSquare p0) { return false; }
    public static boolean isDoorBlocked(zombie.iso.IsoObject p0) { return false; }
    public static boolean isWindowBlocked(zombie.iso.objects.IsoWindow p0) { return false; }
    public static zombie.audio.FMODAmbientWallLevelData alloc() { return null; }
    public void onReleased() {  }
    public static class FMODAmbientWall extends zombie.util.PooledObject {
        zombie.audio.FMODAmbientWallLevelData owner;
        public int x1;
        public int y1;
        public int x2;
        public int y2;
        public FMODAmbientWall() { }
        public boolean isHorizontal() { return false; }
    }
}
