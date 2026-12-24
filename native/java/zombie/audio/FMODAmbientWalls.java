package zombie.audio;

/** Bridge-provided stock surface for the PZ:RE fork (generated from stock signatures). */
public class FMODAmbientWalls {
    public static final boolean ENABLE = false;
    private static zombie.audio.FMODAmbientWalls instance;
    private final zombie.iso.Vector2 tempVector2 = null;
    private final zombie.popman.ObjectPool<?> objectPool = null;
    private final java.util.ArrayList<?> objects = null;
    private final zombie.audio.FMODAmbientWalls.Slot[] slots = null;
    private final zombie.popman.ObjectPool<?> doorLogicPool = null;
    private final zombie.popman.ObjectPool<?> windowLogicPool = null;
    private final zombie.popman.ObjectPool<?> openWallLogicPool = null;
    private final java.util.HashMap<?, ?> instanceCounts = null;
    private final java.util.Comparator<?> comp = null;
    public FMODAmbientWalls() { }
    public static zombie.audio.FMODAmbientWalls getInstance() { return null; }
    public void update() {  }
    public void addObjectsFromChunks() {  }
    public int getExistingSlot(zombie.audio.FMODAmbientWalls.ObjectWithDistance p0) { return 0; }
    public int getFreeSlot() { return 0; }
    public void stopNotPlaying() {  }
    public void squareChanged(zombie.iso.IsoGridSquare p0) {  }
    public void render() {  }
    public static class ObjectWithDistance {
        int x;
        int y;
        int z;
        boolean north;
        zombie.iso.IsoObject object;
        zombie.audio.ObjectAmbientEmitters.PerObjectLogic logic;
        float distSq;
        public ObjectWithDistance() { }
        public zombie.iso.Vector2 getEmitterPosition(zombie.iso.Vector2 p0) { return null; }
        public void setObjectAndLogic(zombie.iso.IsoGridSquare p0) {  }
        public boolean shouldPlay() { return false; }
        public void release() {  }
    }
    public static class OpenWallLogic extends zombie.audio.ObjectAmbientEmitters.PerObjectLogic {
        zombie.iso.IsoGridSquare square;
        boolean north;
        public OpenWallLogic() { }
        public zombie.audio.FMODAmbientWalls.OpenWallLogic init(zombie.iso.IsoGridSquare p0, boolean p1) { return null; }
        public boolean shouldPlaySound() { return false; }
        public java.lang.String getSoundName() { return null; }
        public void startPlaying(zombie.audio.BaseSoundEmitter p0, long p1) {  }
        public void checkParameters(zombie.audio.BaseSoundEmitter p0, long p1) {  }
        public boolean isReachableSquare() { return false; }
    }
    public static class Slot {
        zombie.audio.FMODAmbientWalls.ObjectWithDistance owd;
        zombie.audio.BaseSoundEmitter emitter;
        long instance;
        boolean playing;
        public Slot() { }
        public void playSound(zombie.audio.FMODAmbientWalls.ObjectWithDistance p0) {  }
        public void stopPlaying() {  }
    }
}
