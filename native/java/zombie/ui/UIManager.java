package zombie.ui;

import java.util.ArrayList;
import zombie.core.textures.Texture;
import zombie.core.textures.TextureFBO;
import zombie.iso.IsoObjectPicker;
import zombie.iso.Vector2;

/** Bridge-provided stock UI manager state for the PZ:RE fork. */
public final class UIManager {
    public static int lastMouseX;
    public static int lastMouseY;
    public static IsoObjectPicker.ClickObject picked;
    public static final ArrayList<UIElementInterface> UI = new ArrayList<>();
    public static SpeedControls speedControls;
    public static final ActionProgressBar[] ProgressBar = new ActionProgressBar[4];
    public static float fadeAlpha = 1.0f;
    public static int fadeInTimeMax;
    public static int fadeInTime;
    public static boolean fadingOut;
    public static boolean doTick;
    public static boolean visibleAllUi = true;
    public static TextureFBO uiFbo;
    public static boolean useUiFbo;
    public static Texture black;
    public static boolean suspend;
    public static final Vector2 PickedTileLocal = new Vector2();
    public static final Vector2 PickedTile = new Vector2();
    public static long uiUpdateTimeMS;
    public static long uiUpdateIntervalMS;
    public static long uiRenderTimeMS;
    public static long uiRenderIntervalMS;

    static {
        for (int player = 0; player < ProgressBar.length; player++)
            ProgressBar[player] = new ActionProgressBar(0, 0);
    }

    private UIManager() {
    }

    public static void DrawTexture(Texture texture, double x, double y) { }
    public static void DrawTexture(Texture texture, double x, double y,
                                   double width, double height, double alpha) { }
    public static void update() { }
    public static void render() { }
    public static IsoObjectPicker.ClickObject getPicked() { return picked; }
    public static ArrayList<UIElementInterface> getUI() { return UI; }
    public static SpeedControls getSpeedControls() {
        if (speedControls == null) speedControls = new SpeedControls();
        return speedControls;
    }
    public static ActionProgressBar getProgressBar(int player) {
        return ProgressBar[Math.max(0, Math.min(ProgressBar.length - 1, player))];
    }
    public static Texture getBlack() { return black; }
    public static Vector2 getPickedTileLocal() { return PickedTileLocal; }
    public static Vector2 getPickedTile() { return PickedTile; }
    public static double getMillisSinceLastUpdate() { return 0.0; }
    public static double getSecondsSinceLastUpdate() { return 0.0; }
    public static boolean isModalVisible() { return false; }
    public static void addUI(UIElementInterface element) {
        if (element != null && !UI.contains(element)) UI.add(element);
    }
    public static void removeUI(UIElementInterface element) {
        UI.remove(element);
    }
    /** Stock per-player screen fade state. */
    public static class FadeInfo {
        public int playerIndex;
        public boolean fadeBeforeUi;
        public float fadeAlpha;
        public int fadeTime;
        public int fadeTimeMax;
        public boolean fadingOut;

        public FadeInfo() { }
        public FadeInfo(int player) { playerIndex = player; }
        public boolean isFadeBeforeUI() { return fadeBeforeUi; }
        public void setFadeBeforeUI(boolean value) { fadeBeforeUi = value; }
        public float getFadeAlpha() { return fadeAlpha; }
        public void setFadeAlpha(float value) { fadeAlpha = value; }
        public int getFadeTime() { return fadeTime; }
        public void setFadeTime(int value) { fadeTime = value; }
        public int getFadeTimeMax() { return fadeTimeMax; }
        public void setFadeTimeMax(int value) { fadeTimeMax = value; }
        public boolean isFadingOut() { return fadingOut; }
        public void setFadingOut(boolean value) { fadingOut = value; }
        public void FadeIn(int time) { fadingOut = false; fadeTimeMax = time; }
        public void FadeOut(int time) { fadingOut = true; fadeTimeMax = time; }
        public void update() { }
        public void render() { }
    }
    public static final FadeInfo[] playerFadeInfo = new FadeInfo[4];
    public static final BlinkInfo[] playerBlinkInfo = new BlinkInfo[4];

    /** Stock per-player screen blink state. */
    public static class BlinkInfo {
        public int playerIndex;
        public float alpha;
        public float direction;
        public int blinkTime;
        public int blinkTimeMax;
        public boolean blinking;

        public BlinkInfo() { }
        public BlinkInfo(int player) { playerIndex = player; }
        public void update() { }
        public void render() { }
    }
}
