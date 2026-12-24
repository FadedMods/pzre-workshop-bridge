package zombie.core.opengl;

/** Bridge-provided stock surface for the PZ:RE fork (generated from stock signatures). */
public class RenderSettings {
    private static final RenderSettings INSTANCE = new RenderSettings();
    private final PlayerRenderSettings defaultSettings = new PlayerRenderSettings();
    public RenderSettings() { }
    public float getAmbientForPlayer(int p0) { return 1.0f; }
    public static zombie.core.opengl.RenderSettings getInstance() { return INSTANCE; }
    public zombie.core.opengl.RenderSettings.PlayerRenderSettings getPlayerSettings(int p0) { return defaultSettings; }
    public static class PlayerRenderSettings {
        public PlayerRenderSettings() { }
        public float getAmbient() { return 1.0f; }
        public float getBmod() { return 1.0f; }
        public float getDesaturation() { return 0.0f; }
        public float getGmod() { return 1.0f; }
        public float getNight() { return 0.0f; }
        public float getRmod() { return 1.0f; }
        public float getViewDistance() { return 20.0f; }
        public boolean isApplyNightVisionGoggles() { return false; }
    }
}
