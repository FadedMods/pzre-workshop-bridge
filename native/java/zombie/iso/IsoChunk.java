package zombie.iso;

import zombie.iso.fboRenderChunk.FBORenderLevels;

/** A loaded chunk in the native 8-by-8 tile grid. */
public final class IsoChunk {
    static final int SIZE = 8;

    public int wx;
    public int wy;
    public int minLevel;
    public int maxLevel;
    public long revision;
    long checkedInFrame;
    private final long world;
    private final int chunkX;
    private final int chunkY;
    private final short loadId;

    private IsoChunk(long world, int x, int y) {
        this(world, x, y, null, (short) 0);
    }

    IsoChunk(long world, int x, int y, long[] geometry, short loadId) {
        this.world = world;
        this.wx = this.chunkX = x;
        this.wy = this.chunkY = y;
        this.loadId = loadId;
        if (geometry != null) {
            minLevel = (int) geometry[0];
            maxLevel = (int) geometry[1];
            revision = geometry[2];
        }
    }

    static IsoChunk at(long world, int x, int y) {
        return NativeFishing.hasChunk(world, x, y) ? new IsoChunk(world, x, y) : null;
    }

    boolean sameGeometry(long[] geometry) {
        return geometry[0] == minLevel && geometry[1] == maxLevel && geometry[2] == revision;
    }

    public short getLoadID() { return loadId; }
    public int getMinLevel() { return minLevel; }
    public int getMaxLevel() { return maxLevel; }

    public IsoGridSquare getGridSquare(int localX, int localY, int level) {
        if (localX < 0 || localX >= SIZE || localY < 0 || localY >= SIZE) return null;
        var cell = IsoCell.getInstance();
        if (cell == null || !cell.belongsTo(world)) return null;
        return cell.getGridSquare(chunkX * SIZE + localX, chunkY * SIZE + localY, level);
    }

    public int getNumberOfWaterTiles() {
        return NativeFishing.waterTileCount(world, chunkX, chunkY);
    }

    public boolean IsOnScreen(boolean checkPlayers) {
        return isVisibleToPlayer(0);
    }

    public FBORenderLevels getRenderLevels(int player) {
        return new FBORenderLevels(this, player);
    }

    public void loadInMainThread() {}

    public void addSurvivorInHorde(boolean female) {}

    public boolean isVisibleToPlayer(int player) {
        return NativeFishing.chunkVisible(world, chunkX, chunkY, player);
    }

    public int adjacentChunkLoadedCounter = 1;
    public zombie.core.utils.BoundedQueue floorBloodSplats = new zombie.core.utils.BoundedQueue();
    public static zombie.util.CappedConcurrentQueue loadGridSquare;
    public boolean loaded = true;
    public static byte[][] renderByIndex;
}
