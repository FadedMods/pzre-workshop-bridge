package zombie.core;

import java.util.Objects;
import pzre.bridge.FpeVulkanBridge;
import pzre.bridge.NativeItemModels;
import zombie.core.textures.TextureDraw;

/** Runs stock generic drawer callbacks within the native town render pass. */
public final class SpriteRenderer {
    public static final SpriteRenderer instance = new SpriteRenderer();

    public SpriteRenderer() {}

    public TextureDraw drawGeneric(TextureDraw.GenericDrawer drawer) {
        Objects.requireNonNull(drawer, "drawer");
        try {
            if (!NativeItemModels.inFrame())
                throw new IllegalStateException("Generic drawer requires the current native town render pass");
            TextureDraw command = new TextureDraw();
            if (!FpeVulkanBridge.captureWorldDrawer(drawer) && !FpeVulkanBridge.captureEffectDrawer(drawer))
                drawer.render(command);
            return command;
        } finally {
            drawer.postRender();
        }
    }
}
