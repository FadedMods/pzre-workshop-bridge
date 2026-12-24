package zombie.audio;

/** Bridge-provided stock surface for the PZ:RE fork (generated from stock signatures). */
public class MusicThreatConfig {
    private static zombie.audio.MusicThreatConfig instance;
    private final java.util.ArrayList<?> statusList = null;
    private final java.util.HashMap<?, ?> statusById = null;
    public MusicThreatConfig() { }
    public static zombie.audio.MusicThreatConfig getInstance() { return null; }
    public void initStatuses(se.krka.kahlua.j2se.KahluaTableImpl p0) {  }
    public int getStatusCount() { return 0; }
    public java.lang.String getStatusIdByIndex(int p0) { return null; }
    public float getStatusIntensityByIndex(int p0) { return 0; }
    public float getStatusIntensity(java.lang.String p0) { return 0; }
    public void setStatusIntensityOverride(java.lang.String p0, float p1) {  }
    public float getStatusIntensityOverride(java.lang.String p0) { return 0; }
    public boolean isStatusIntensityOverridden(java.lang.String p0) { return false; }
    public static class Status {
        java.lang.String id;
        float intensity;
        float intensityOverride;
        public Status() { }
    }
}
