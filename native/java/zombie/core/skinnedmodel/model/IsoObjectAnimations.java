package zombie.core.skinnedmodel.model;

/** Bridge-provided stock surface for the PZ:RE fork (generated from stock signatures). */
public class IsoObjectAnimations {
    public java.util.ArrayList animatedObjects = new java.util.ArrayList();
    public IsoObjectAnimations() { }
    public zombie.core.skinnedmodel.animation.AnimationPlayer getAnimationPlayer(zombie.iso.IsoObject p0) { return null; }
    public org.joml.Matrix4f getAttachmentTransform(zombie.iso.IsoObject p0, java.lang.String p1, org.joml.Matrix4f p2) { return null; }
    private static final IsoObjectAnimations INSTANCE = new IsoObjectAnimations();
    public static zombie.core.skinnedmodel.model.IsoObjectAnimations getInstance() { return INSTANCE; }
    public static class AnimatedObject {
        public AnimatedObject() { }
    }
    public static class MatrixPaletteForFrame {
        public MatrixPaletteForFrame() { }
    }
}
