package zombie.iso;

/** Bridge-provided stock surface for the PZ:RE fork (generated from stock signatures). */
public class IsoPuddles {
    public IsoPuddles() { }

    private static final IsoPuddles INSTANCE = new IsoPuddles();
    public static zombie.core.opengl.SharedVertexBufferObjects VBOs;
    public static zombie.iso.IsoPuddles getInstance() { return INSTANCE; }
    public float getPuddlesSizeFinalValue() { return 0; }
    public float getWetGroundFinalValue() { return 0; }
}
