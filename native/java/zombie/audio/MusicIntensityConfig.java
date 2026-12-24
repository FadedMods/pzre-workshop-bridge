package zombie.audio;

/** Bridge-provided stock surface for the PZ:RE fork (generated from stock signatures). */
public class MusicIntensityConfig {
    private static zombie.audio.MusicIntensityConfig instance;
    private final java.util.ArrayList<?> events = null;
    private final java.util.HashMap<?, ?> eventById = null;
    public MusicIntensityConfig() { }
    public static zombie.audio.MusicIntensityConfig getInstance() { return null; }
    public void initEvents(se.krka.kahlua.j2se.KahluaTableImpl p0) {  }
    public zombie.audio.MusicIntensityEvent triggerEvent(java.lang.String p0, zombie.audio.MusicIntensityEvents p1) { return null; }
    public void checkHealthPanelVisible(zombie.characters.IsoGameCharacter p0) {  }
    public void restoreToFullHealth(zombie.characters.IsoGameCharacter p0) {  }
    public static class Event {
        java.lang.String id;
        float intensity;
        long duration;
        boolean multiple;
        public Event() { }
    }
}
