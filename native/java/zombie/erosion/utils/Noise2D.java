package zombie.erosion.utils;

/** Bridge-provided stock surface for the PZ:RE fork (generated from stock signatures). */
public class Noise2D {
    private java.util.ArrayList layers;
    private static int[] perm;
    public Noise2D() { }
    public static class Layer {
        public float freq;
        public float amp;
        public int[] p;
        public Layer() { }
    }
}
