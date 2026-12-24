package zombie.core.skinnedmodel.model;

/** Bridge-provided stock surface for the PZ:RE fork (generated from stock signatures). */
public class IsoObjectModelDrawer extends zombie.core.textures.TextureDraw.GenericDrawer {
    private float x;
    private float y;
    private float z;
    private org.joml.Matrix4f transform;
    private zombie.core.skinnedmodel.model.Model model;
    private zombie.scripting.objects.ModelScript modelScript;
    private zombie.core.textures.Texture texture;
    private java.nio.FloatBuffer matrixPalette;
    private float tintR;
    private float tintG;
    private float tintB;
    private float hue;
    private float ambientR;
    private float ambientG;
    private float ambientB;
    public IsoObjectModelDrawer() { }
    public static zombie.core.skinnedmodel.model.IsoObjectModelDrawer.RenderStatus renderMain(zombie.iso.SpriteModel p0, float p1, float p2, float p3, zombie.core.textures.ColorInfo p4, float p5) { return null; }
    public static zombie.core.skinnedmodel.model.IsoObjectModelDrawer.RenderStatus renderMain(zombie.iso.SpriteModel p0, float p1, float p2, float p3, zombie.core.textures.ColorInfo p4, float p5, zombie.core.skinnedmodel.animation.AnimationPlayer p6) { return null; }
    public static zombie.core.skinnedmodel.model.IsoObjectModelDrawer.RenderStatus renderMain(zombie.iso.SpriteModel p0, float p1, float p2, float p3, zombie.core.textures.ColorInfo p4, float p5, zombie.iso.SpriteModel p6, org.joml.Matrix4f p7, boolean p8, boolean p9) { return null; }
    public void render() {  }
    public static class FloatBufferPool extends zombie.popman.ObjectPool {
        public FloatBufferPool() { }
        public int size() { return 0; }
    }
    public enum RenderStatus {
        NoModel, Failed, Loading, Ready;
    }
    public static class WorldModelCamera {
        public WorldModelCamera() { }
    }
}
