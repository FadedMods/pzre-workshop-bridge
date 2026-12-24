package zombie.core;

import java.util.Objects;
import pzre.bridge.FpeVulkanBridge;
import pzre.bridge.NativeItemModels;
import pzre.bridge.ViewpointRenderBridge;
import zombie.core.textures.TextureDraw;

/** Runs stock generic drawer callbacks within the native town render pass. */
public final class SpriteRenderer {
    public static final SpriteRenderer instance = new SpriteRenderer();
    private int mainStateIndex;
    private int renderStateIndex;

    public SpriteRenderer() {}

    public int getMainStateIndex() { return mainStateIndex; }
    public int getRenderStateIndex() { return renderStateIndex; }

    public TextureDraw drawGeneric(TextureDraw.GenericDrawer drawer) {
        Objects.requireNonNull(drawer, "drawer");
        try {
            TextureDraw command = new TextureDraw();
            if (ViewpointRenderBridge.captureDrawer(drawer))
                return command;
            if (!NativeItemModels.inFrame())
                throw new IllegalStateException("Generic drawer requires the current native town render pass");
            if (!FpeVulkanBridge.captureWorldDrawer(drawer) && !FpeVulkanBridge.captureEffectDrawer(drawer))
                drawer.render(command);
            return command;
        } finally {
            drawer.postRender();
        }
    }

    public void postRender() { }

    public enum WallShaderTexRender {
        All, LeftOnly, RightOnly;
    }
    private void buildStateDrawBuffer(zombie.core.sprite.SpriteRenderState state) { }
    private void buildStateUIDrawBuffer(zombie.core.sprite.SpriteRenderState state) { }

    public void renderClamped(zombie.core.textures.Texture p0, int p1, int p2, int p3, int p4, int p5, int p6, int p7, int p8, float p9, float p10, float p11, float p12, java.util.function.Consumer p13) {  }
    public void pushFrameDown() {  }
    public zombie.core.sprite.SpriteRenderState acquireStateForRendering(java.util.function.BooleanSupplier p0) { return null; }

    public static class RingBuffer {
        public RingBuffer() { }
    
        public boolean restoreBoundTextures;
        public boolean restoreVbos;
}

    public static zombie.core.SpriteRenderer.RingBuffer ringBuffer = new RingBuffer();
    public zombie.core.sprite.SpriteRendererStates states = new zombie.core.sprite.SpriteRendererStates();
    public void renderi(zombie.core.textures.Texture p0, int p1, int p2, int p3, int p4, float p5, float p6, float p7, float p8, java.util.function.Consumer p9) {  }
}
