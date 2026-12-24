package zombie.core.skinnedmodel.model;

import zombie.iso.Vector3;
import zombie.scripting.objects.ModelAttachment;

/** A placed model instance. */
public class ModelInstance {
    public zombie.core.skinnedmodel.model.Model model;

    public void getAttachmentWorldPosition(ModelAttachment attachment, Vector3 direction, Vector3 result) {}

    public ModelAttachment getAttachmentById(String id) { return null; }

    public static class EffectLight {
        public EffectLight() { }
    }

    public zombie.core.skinnedmodel.animation.AnimationPlayer animPlayer;
    public java.lang.String attachmentNameParent;
    public float hue;
    public zombie.core.skinnedmodel.model.ModelInstance matrixModel;
    public zombie.scripting.objects.ModelScript modelScript;
    public zombie.iso.IsoMovingObject object;
    public zombie.core.skinnedmodel.model.ModelInstance parent;
    public java.lang.String parentBoneName;
    public int renderRefCount;
    public java.util.ArrayList sub;
    public zombie.core.textures.Texture tex;
    public float tintB;
    public float tintG;
    public float tintR;
    public zombie.core.skinnedmodel.visual.ItemVisual getItemVisual() { return null; }
    public zombie.core.skinnedmodel.model.ModelInstanceTextureInitializer getTextureInitializer() { return null; }
    public boolean hasTextureCreator() { return false; }
    public void updateLights() {  }
}
