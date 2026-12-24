package zombie.core.skinnedmodel;

import zombie.characters.IsoGameCharacter;
import zombie.core.skinnedmodel.model.Model;

/** Model slots drawn by the character preview and rider camera. */
public final class ModelManager {
    public static final ModelManager instance = new ModelManager();

    public static final class ModelSlot {
        public IsoGameCharacter character;
    
        public void Update(float p0) {  }

        public zombie.core.skinnedmodel.model.ModelInstance model;
        public boolean remove;
        public int renderRefCount;
        public java.util.ArrayList sub;
}

    public void DoCharacterModelEquipped(IsoGameCharacter character, ModelSlot slot) {}

    public void DoCharacterModelParts(IsoGameCharacter character, ModelSlot slot) {}

    public Model getLoadedModel(String name) {
        // The fork's Vulkan model cache has no stock Java model handles.
        return null;
    }

    public static boolean noOpenGL;
    public boolean derefModelInstance(zombie.core.skinnedmodel.model.ModelInstance p0) { return false; }
    public zombie.core.skinnedmodel.animation.AnimationClip getAnimationClip(java.lang.String p0) { return null; }
    public int getTextureFlags() { return 0; }
    public void resetModelInstance(zombie.core.skinnedmodel.model.ModelInstance p0, java.lang.Object p1) {  }
}
