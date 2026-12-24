package zombie.audio;

/** Bridge-provided stock surface for the PZ:RE fork (generated from stock signatures). */
public class ObjectAmbientEmitters {
    private static final int MAX_PARAMETERS = 0;
    private final java.util.HashMap<?, ?> powerPolicyMap = null;
    private static zombie.audio.ObjectAmbientEmitters instance;
    static final zombie.iso.Vector2 tempVector2 = null;
    private final gnu.trove.map.hash.THashMap<?, ?> added = null;
    private final zombie.popman.ObjectPool<?> objectPool = null;
    private final java.util.List<?> objects = null;
    private final zombie.audio.ObjectAmbientEmitters.Slot[] slots = null;
    private final java.util.Comparator<?> comp = null;
    static {};
    public ObjectAmbientEmitters() { }
    public static zombie.audio.ObjectAmbientEmitters getInstance() { return null; }
    public void removeObject(zombie.iso.IsoObject p0) {  }
    public void update() {  }
    public void addObjectsFromChunks() {  }
    public boolean shouldPlay(zombie.iso.IsoObject p0, zombie.audio.ObjectAmbientEmitters.PerObjectLogic p1) { return false; }
    public int getExistingSlot(zombie.iso.IsoObject p0) { return 0; }
    public int getFreeSlot() { return 0; }
    public void stopNotPlaying() {  }
    public void render() {  }
    public static void Reset() {  }
    public static class AmbientSoundLogic extends zombie.audio.ObjectAmbientEmitters.PerObjectLogic {
        zombie.audio.ObjectAmbientEmitters.PowerPolicy powerPolicy;
        boolean hasGeneratorParameter;
        public AmbientSoundLogic() { }
        public zombie.audio.ObjectAmbientEmitters.PerObjectLogic init(zombie.iso.IsoObject p0) { return null; }
        public boolean shouldPlaySound() { return false; }
        public java.lang.String getSoundName() { return null; }
        public void startPlaying(zombie.audio.BaseSoundEmitter p0, long p1) {  }
        public void checkParameters(zombie.audio.BaseSoundEmitter p0, long p1) {  }
    }
    public static class ChunkData {
        final gnu.trove.map.hash.THashMap<?, ?> objects = null;
        public ChunkData() { }
        public boolean hasObject(zombie.iso.IsoObject p0) { return false; }
        public void addObject(zombie.iso.IsoObject p0, zombie.audio.ObjectAmbientEmitters.PerObjectLogic p1) {  }
        public void removeObject(zombie.iso.IsoObject p0) {  }
        public void reset() {  }
    }
    public static class DoorLogic extends zombie.audio.ObjectAmbientEmitters.PerObjectLogic {
        public DoorLogic() { }
        public boolean shouldPlaySound() { return false; }
        public java.lang.String getSoundName() { return null; }
        public void startPlaying(zombie.audio.BaseSoundEmitter p0, long p1) {  }
        public void checkParameters(zombie.audio.BaseSoundEmitter p0, long p1) {  }
        public boolean isReachableSquare() { return false; }
    }
    public static class FridgeHumLogic extends zombie.audio.ObjectAmbientEmitters.PerObjectLogic {
        static zombie.scripting.objects.SoundKey[] soundNames;
        int choice;
        static {};
        public FridgeHumLogic() { }
        public zombie.audio.ObjectAmbientEmitters.PerObjectLogic init(zombie.iso.IsoObject p0) { return null; }
        public boolean shouldPlaySound() { return false; }
        public java.lang.String getSoundName() { return null; }
        public void startPlaying(zombie.audio.BaseSoundEmitter p0, long p1) {  }
        public void checkParameters(zombie.audio.BaseSoundEmitter p0, long p1) {  }
    }
    public static class ObjectWithDistance {
        zombie.iso.IsoObject object;
        zombie.audio.ObjectAmbientEmitters.PerObjectLogic logic;
        float distSq;
        public ObjectWithDistance() { }
    }
    public static abstract class PerObjectLogic {
        public zombie.iso.IsoObject object;
        public final float[] parameterValues = null;
        public PerObjectLogic() { }
        public zombie.audio.ObjectAmbientEmitters.PerObjectLogic init(zombie.iso.IsoObject p0) { return null; }
        public void setParameterValue(int p0, zombie.audio.BaseSoundEmitter p1, long p2, java.lang.String p3, float p4) {  }
        public void setParameterValue(int p0, zombie.audio.BaseSoundEmitter p1, long p2, fmod.fmod.FMOD_STUDIO_PARAMETER_DESCRIPTION p3, float p4) {  }
        public abstract boolean shouldPlaySound();
        public abstract java.lang.String getSoundName();
        public abstract void startPlaying(zombie.audio.BaseSoundEmitter p0, long p1);
        public void stopPlaying(zombie.audio.BaseSoundEmitter p0, long p1) {  }
        public abstract void checkParameters(zombie.audio.BaseSoundEmitter p0, long p1);
    }
    public enum PowerPolicy {
        NotRequired, InteriorHydro, ExteriorOK, StreetLight;
    }
    public static class Slot {
        zombie.iso.IsoObject object;
        zombie.audio.ObjectAmbientEmitters.PerObjectLogic logic;
        zombie.audio.BaseSoundEmitter emitter;
        long instance;
        boolean playing;
        public Slot() { }
        public void playSound(zombie.iso.IsoObject p0, zombie.audio.ObjectAmbientEmitters.PerObjectLogic p1) {  }
        public void stopPlaying() {  }
    }
    public static class TentAmbianceLogic extends zombie.audio.ObjectAmbientEmitters.PerObjectLogic {
        public TentAmbianceLogic() { }
        public boolean shouldPlaySound() { return false; }
        public java.lang.String getSoundName() { return null; }
        public void startPlaying(zombie.audio.BaseSoundEmitter p0, long p1) {  }
        public void checkParameters(zombie.audio.BaseSoundEmitter p0, long p1) {  }
    }
    public static class TreeAmbianceLogic extends zombie.audio.ObjectAmbientEmitters.PerObjectLogic {
        public TreeAmbianceLogic() { }
        public boolean shouldPlaySound() { return false; }
        public java.lang.String getSoundName() { return null; }
        public void startPlaying(zombie.audio.BaseSoundEmitter p0, long p1) {  }
        public void stopPlaying(zombie.audio.BaseSoundEmitter p0, long p1) {  }
        public void checkParameters(zombie.audio.BaseSoundEmitter p0, long p1) {  }
    }
    public static class WaterDripLogic extends zombie.audio.ObjectAmbientEmitters.PerObjectLogic {
        public WaterDripLogic() { }
        public boolean shouldPlaySound() { return false; }
        public java.lang.String getSoundName() { return null; }
        public void startPlaying(zombie.audio.BaseSoundEmitter p0, long p1) {  }
        public void checkParameters(zombie.audio.BaseSoundEmitter p0, long p1) {  }
    }
    public static class WindowLogic extends zombie.audio.ObjectAmbientEmitters.PerObjectLogic {
        public WindowLogic() { }
        public boolean shouldPlaySound() { return false; }
        public java.lang.String getSoundName() { return null; }
        public void startPlaying(zombie.audio.BaseSoundEmitter p0, long p1) {  }
        public void checkParameters(zombie.audio.BaseSoundEmitter p0, long p1) {  }
        public boolean isReachableSquare() { return false; }
    }
}
