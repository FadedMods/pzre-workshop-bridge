package zombie.debug;

/** Bridge-provided stock surface for the PZ:RE fork (generated from stock signatures). */
public class DebugOptions {
    public DebugOptions() { }

    public zombie.debug.options.Animation animation = new zombie.debug.options.Animation();
    public static zombie.debug.DebugOptions instance = new DebugOptions();
    public zombie.debug.options.Terrain terrain = new zombie.debug.options.Terrain();
}
