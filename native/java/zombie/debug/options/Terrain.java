package zombie.debug.options;

/** Bridge-provided stock surface for the PZ:RE fork (generated from stock signatures). */
public class Terrain {
    public Terrain() { }

    public static class RenderTiles {
        public RenderTiles() { }
    
        public zombie.debug.BooleanDebugOption bloodDecals = new zombie.debug.BooleanDebugOption();
    }

    public zombie.debug.options.Terrain.RenderTiles renderTiles = new RenderTiles();
}
