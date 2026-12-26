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

    public static void DrawTexture(Texture texture, double x, double y) {
        if (texture == null) return;
        nativeDrawTexture(texture.getName(), x, y, texture.getWidth(), texture.getHeight(), 1.0, 1.0, 1.0, 1.0);
    }
    public static void DrawTexture(Texture texture, double x, double y,
                                   double width, double height, double alpha) {
        if (texture == null || width <= 0.0 || height <= 0.0 || alpha <= 0.0) return;
        nativeDrawTexture(texture.getName(), x, y, width, height, 1.0, 1.0, 1.0, alpha);
    }
    public static void update() {
        if (!visibleAllUi || suspend) return;
        for (int i = 0; i < UI.size(); i++) {
            UIElementInterface el = UI.get(i);
            if (el != null && Boolean.TRUE.equals(el.isVisible())) {
                try { el.update(); } catch (Throwable ignored) { }
            }
        }
    }
    public static void render() {
        if (!visibleAllUi || suspend) return;
        for (int i = 0; i < UI.size(); i++) {
            UIElementInterface el = UI.get(i);
            if (el != null && Boolean.TRUE.equals(el.isVisible())) {
                try {
                    Double ex = el.getX(), ey = el.getY(), ew = el.getWidth(), eh = el.getHeight();
                    if (ex != null && ey != null && ew != null && eh != null && ew > 0 && eh > 0) {
                        nativeRegisterHit((int) Math.round(ex), (int) Math.round(ey),
                            (int) Math.round(ew), (int) Math.round(eh), el.isModalVisible());
                    }
                    el.render();
                } catch (Throwable ignored) { }
            }
        }
    }
    public static void nativeTickAndRender(int mouseX, int mouseY) {
        lastMouseX = mouseX;
        lastMouseY = mouseY;
        if (UI.isEmpty()) return;
        update();
        render();
    }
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
    public static boolean isModalVisible() { return nativeIsModalVisible(); }
    public static boolean isReplacementActive() { return nativeIsReplacementActive(); }
    public static void addUI(UIElementInterface element) {
        if (element != null && !UI.contains(element)) UI.add(element);
    }
    public static void removeUI(UIElementInterface element) {
        UI.remove(element);
    }

    public static native void nativeDrawRect(double x, double y, double w, double h,
                                             double r, double g, double b, double a);
    public static native void nativeDrawTexture(String path, double x, double y, double w, double h,
                                                double r, double g, double b, double a);
    public static native void nativeDrawText(int fontSize, double x, double y, String text,
                                             double r, double g, double b, double a);
    public static native void nativeRegisterHit(int x, int y, int w, int h, boolean modal);
    public static native int nativeGetMouseX();
    public static native int nativeGetMouseY();
    public static native boolean nativeIsModalVisible();
    public static native boolean nativeIsReplacementActive();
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
