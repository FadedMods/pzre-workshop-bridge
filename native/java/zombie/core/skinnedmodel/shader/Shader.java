package zombie.core.skinnedmodel.shader;

import org.joml.Matrix4f;
import zombie.core.skinnedmodel.model.ModelInstanceRenderData;
import zombie.core.skinnedmodel.model.ModelSlotRenderData;

/** Shader handle used by skinned mesh draw calls. */
public class Shader {
    public void setTransformMatrix(Matrix4f matrix, boolean reset) {}

    public void startCharacter(ModelSlotRenderData slot, ModelInstanceRenderData instance) {
        setTransformMatrix(null, false);
    }
}