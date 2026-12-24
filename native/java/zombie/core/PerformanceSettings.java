package zombie.core;

/** Stock performance toggles read by vehicle mods. */
public final class PerformanceSettings {
    public static boolean newRoofHiding;
    public static int lightingFps;

    public static int getLockFPS() { return 0; }
    public boolean isFramerateUncapped() { return false; }

    public static zombie.core.PerformanceSettings instance = new PerformanceSettings();
    public static boolean interpolateAnims;
    public void setFramerateUncapped(boolean p0) {  }
    public static void setLockFPS(int p0) {  }
}
