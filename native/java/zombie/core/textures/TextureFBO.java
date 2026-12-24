package zombie.core.textures;

/** Bridge-provided stock framebuffer object handle for the PZ:RE fork. */
public class TextureFBO {
    public int lastID;
    private Texture texture;
    private boolean drawing;

    public TextureFBO() {
    }

    public TextureFBO(Texture texture) {
        this.texture = texture;
    }

    public Texture getTexture() { return texture; }
    public void setTexture(Texture texture) { this.texture = texture; }
    public void startDrawing() { startDrawing(false, false); }
    public void startDrawing(boolean clearColor, boolean clearDepth) { drawing = true; }
    public void endDrawing() { drawing = false; }
    public boolean isDrawing() { return drawing; }
    public void reset() { drawing = false; }
    public void destroy() {
        drawing = false;
        texture = null;
    }
}
