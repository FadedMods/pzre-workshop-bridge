package zombie.core.skinnedmodel.model;

import zombie.core.skinnedmodel.shader.Shader;

/** Mesh buffers drawn by weapon and character passes. */
public class VertexBufferObject {
    private Vbo handle;
    private VertexFormat vertexFormat;
    private int[] elements;

    public static class Vbo {
    }

    public static class VertexFormat {
    }

    public void Draw(Shader shader) {}

    public void Draw(Vbo buffer, VertexFormat format, Shader shader, int count) {}

    public void DrawInstanced(Shader shader, int count) {}

    public void DrawInstanced(Vbo buffer, VertexFormat format, Shader shader, int count, int instances) {}
}