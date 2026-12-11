package zombie.core.textures;

/** Command passed to a generic drawer during the native render pass. */
public final class TextureDraw {
    public abstract static class GenericDrawer {
        public abstract void render();

        public void render(TextureDraw command) { render(); }

        public void postRender() {}
    }
}
