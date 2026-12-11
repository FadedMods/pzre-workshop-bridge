package zombie.core.skinnedmodel.model;

import zombie.core.skinnedmodel.shader.Shader;

/** Skinned model handle returned by animal visuals. */
public class Model {
    public void DrawSolid(ModelSlotRenderData slot, ModelInstanceRenderData instance) {
        new Shader().startCharacter(slot, instance);
    }
}
