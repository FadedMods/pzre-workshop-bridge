package zombie.core.skinnedmodel.model;

import zombie.core.skinnedmodel.shader.Shader;

/** Skinned model handle returned by animal visuals. */
public class Model {
    public void DrawSolid(ModelSlotRenderData slot, ModelInstanceRenderData instance) {
        new Shader().startCharacter(slot, instance);
    }

    public void CreateShader(java.lang.String p0) {  }

    public zombie.core.skinnedmodel.shader.Shader effect;
    public boolean isStatic;
    public zombie.core.skinnedmodel.model.ModelMesh mesh;
    public java.lang.Object tag;
    public zombie.core.textures.Texture tex;
    public static void boneToWorldCoords(zombie.characters.IsoGameCharacter p0, int p1, zombie.iso.Vector3 p2) {  }
    public static void vectorToWorldCoords(float p0, float p1, float p2, float p3, zombie.iso.Vector3 p4) {  }
}
