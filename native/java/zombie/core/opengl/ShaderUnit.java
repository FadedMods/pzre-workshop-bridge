package zombie.core.opengl;

import org.lwjgl.opengl.GL20;

/** Shader compile unit ballistics mods wrap. */
public class ShaderUnit {
    public enum Type { Vertex, Fragment }

    public ShaderUnit(ShaderProgram program, String file, Type type) {}

    public String getFileName() { return ""; }
    public Type getType() { return Type.Fragment; }
    public boolean isCompiled() { return false; }
    public boolean isAttached() { return false; }
    public boolean attach() { return false; }
    public void destroy() {}
    public int getGLID() { return 0; }
    public int getParentShaderProgramGLID() { return 0; }

    public boolean compile() {
        GL20.glShaderSource(0, "");
        return true;
    }
}
