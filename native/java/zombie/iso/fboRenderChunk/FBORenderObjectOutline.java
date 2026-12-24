package zombie.iso.fboRenderChunk;

/** Bridge-provided stock surface for the PZ:RE fork (generated from stock signatures). */
public class FBORenderObjectOutline {
    public FBORenderObjectOutline() { }
    public long getDuringUIRenderTime(int p0, zombie.iso.IsoObject p1) { return 0; }
    public long getDuringUIUpdateTime(int p0, zombie.iso.IsoObject p1) { return 0; }
    private static final FBORenderObjectOutline INSTANCE = new FBORenderObjectOutline();
    public static zombie.iso.fboRenderChunk.FBORenderObjectOutline getInstance() { return INSTANCE; }
    public static class Drawer extends zombie.core.textures.TextureDraw.GenericDrawer {
        public Drawer() { }
        public void render() {  }
    }
    public static class Drawer2 extends zombie.core.textures.TextureDraw.GenericDrawer {
        public Drawer2() { }
        public void render() {  }
    }
    public static class PerPlayerData {
        public PerPlayerData() { }
    }
}
