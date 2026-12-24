package zombie.iso.fboRenderChunk;

/** Bridge-provided stock surface for the PZ:RE fork (generated from stock signatures). */
public class FBORenderSnow {
    private static final FBORenderSnow INSTANCE = new FBORenderSnow();
    public FBORenderSnow() { }
    public static zombie.iso.fboRenderChunk.FBORenderSnow getInstance() { return INSTANCE; }
    public static class ChunkLevel {
        public ChunkLevel() { }
    }
    public static class SnowGrid {
        public SnowGrid() { }
    }
    public static class SnowGridTiles {
        public SnowGridTiles() { }
    }
    public void updateSnow(zombie.iso.IsoChunk chunk, int x, int y) { }
}
