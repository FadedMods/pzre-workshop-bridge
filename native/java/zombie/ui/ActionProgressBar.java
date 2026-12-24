package zombie.ui;

import zombie.core.textures.Texture;

/** Bridge-provided stock action progress bar for the PZ:RE fork. */
public final class ActionProgressBar extends UIElement {
    Texture background;
    Texture foreground;
    float deltaValue;
    float animationProgress;
    public int delayHide;
    private float value;

    public ActionProgressBar(int player, int index) {
        super();
    }

    @Override public void render() { }
    public void setValue(float value) {
        this.value = Math.max(0.0f, Math.min(1.0f, value));
    }
    public float getValue() { return value; }
    public void update(int player) { }

    public void updateScreenPos(int p0) {  }
}
