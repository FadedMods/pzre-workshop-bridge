package zombie.core.skinnedmodel.model;

/** Bridge-provided stock surface for the PZ:RE fork (generated from stock signatures). */
public class ModelInstanceTextureCreator extends zombie.core.textures.TextureDraw.GenericDrawer {
    private zombie.core.skinnedmodel.model.ModelInstanceTextureCreator.CharacterData chrData;
    private boolean[] holeMask;
    private java.util.ArrayList itemData;
    public ModelInstanceTextureCreator() { }
    public static zombie.core.skinnedmodel.model.ModelInstanceTextureCreator alloc() { return null; }
    public void init(zombie.characters.IsoGameCharacter p0) {  }
    public void init(zombie.core.skinnedmodel.visual.BaseVisual p0, zombie.core.skinnedmodel.visual.ItemVisuals p1, zombie.core.skinnedmodel.model.ModelInstance p2) {  }
    public boolean isRendered() { return false; }
    public void render() {  }
    public static class CharacterData {
        public zombie.core.skinnedmodel.model.ModelInstance modelInstance;
        public zombie.core.skinnedmodel.model.CharacterMask mask;
        public java.lang.String maskFolder;
        public java.lang.String baseTexture;
        public float[] blood;
        public float[] dirt;
        public CharacterData() { }
    }
    public static class ItemData {
        public zombie.core.skinnedmodel.model.ModelInstance modelInstance;
        public zombie.core.skinnedmodel.model.CharacterMask mask;
        public java.lang.String maskFolder;
        public java.lang.String baseTexture;
        public int category;
        public zombie.core.ImmutableColor tint;
        public float hue;
        public java.lang.String decalTexture;
        public int decalX;
        public int decalY;
        public int decalWidth;
        public int decalHeight;
        public float[] blood;
        public float[] dirt;
        public float[] basicPatches;
        public float[] denimPatches;
        public float[] leatherPatches;
        public float[] hole;
        public zombie.popman.ObjectPool pool;
        public ItemData() { }
    }
}
