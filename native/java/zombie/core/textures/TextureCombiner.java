package zombie.core.textures;

/** Bridge-provided stock texture combiner for the PZ:RE fork. */
public final class TextureCombiner {
    private final java.util.ArrayList<CombinerFBO> fboPool = new java.util.ArrayList<>();
    public static final TextureCombiner instance = new TextureCombiner();
    public static int count;

    private TextureCombiner() {
    }

    public void releaseTexture(Texture texture) { }
    public Texture combine(String name, Texture first, Texture second) { return first; }

    /** Stock combiner framebuffer pool entry. */
    public static class CombinerFBO {
        public java.util.ArrayDeque textures;
        public CombinerFBO() { }
    }
}
