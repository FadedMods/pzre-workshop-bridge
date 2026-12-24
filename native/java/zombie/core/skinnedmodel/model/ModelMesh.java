package zombie.core.skinnedmodel.model;

import zombie.core.skinnedmodel.shader.Shader;

/** A skinned mesh drawn by the weapon and character passes. */
public class ModelMesh {
    public void Draw(Shader shader) {}

    public void DrawInstanced(Shader shader, int count) {}

    public java.lang.String fullPath;
    public org.joml.Vector3f maxXyz;
    public org.joml.Vector3f minXyz;
    public int modificationCount;
    public org.joml.Matrix4f transform;
    public zombie.core.skinnedmodel.model.VertexBufferObject vb;
    public boolean isReady() { return false; }
}