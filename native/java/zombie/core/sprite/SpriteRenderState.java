package zombie.core.sprite;

import zombie.core.textures.TextureDraw;
import zombie.core.textures.TextureFBO;

/** Bridge-provided stock sprite render state for the PZ:RE fork. */
public final class SpriteRenderState extends GenericSpriteRenderState {
    public TextureFBO fbo;
    public int index;
    public int numSprites;
    public TextureDraw[] sprite;
    public final SpriteRenderStateUI stateUi = new SpriteRenderStateUI();
    public long time;
    public int playerIndex;

    public SpriteRenderState() {
        super();
    }

    public SpriteRenderState(int playerIndex) {
        super();
        this.playerIndex = playerIndex;
    }

    public void clear() {
        index = 0;
        numSprites = 0;
    }

    public void prePopulating() { }
}
