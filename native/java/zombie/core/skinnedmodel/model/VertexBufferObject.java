package zombie.core.skinnedmodel.model;

import zombie.core.skinnedmodel.shader.Shader;

/** Mesh buffers drawn by weapon and character passes. */
public class VertexBufferObject {
    private Vbo handle;
    private VertexFormat vertexFormat;
    private int[] elements;

    public static class Vbo {
    
        public int eboId;
        public int numElements;
        public int vboId;
        public int vertexStride;
}

    public static class VertexFormat {
    
        public zombie.core.skinnedmodel.model.VertexBufferObject.VertexElement getElement(int p0) { return null; }
        public int getNumElements() { return 0; }
}

    public void Draw(Shader shader) {}

    public void Draw(Vbo buffer, VertexFormat format, Shader shader, int count) {}

    public void DrawInstanced(Shader shader, int count) {}

    public void DrawInstanced(Vbo buffer, VertexFormat format, Shader shader, int count, int instances) {}
    /** Stock vertex array kinds. */
    public enum VertexType {
        VertexArray, NormalArray, ColorArray, IndexArray, TextureCoordArray,
        TangentArray, BlendWeightArray, BlendIndexArray, Depth
    }

    public static class VertexElement {
        public VertexElement() { }
    
        public int byteOffset;
        public zombie.core.skinnedmodel.model.VertexBufferObject.VertexType type;
}
}
