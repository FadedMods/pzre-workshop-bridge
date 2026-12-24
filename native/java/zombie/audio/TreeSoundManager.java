package zombie.audio;

/** Bridge-provided stock surface for the PZ:RE fork (generated from stock signatures). */
public class TreeSoundManager {
    private static final int TREE_SOUND_RADIUS = 0;
    private final java.util.ArrayList<?> squares = null;
    private final zombie.audio.TreeSoundManager.Slot[] slots = null;
    private final java.util.Comparator<?> comp = null;
    public TreeSoundManager() { }
    public void addSquare(zombie.iso.IsoGridSquare p0) {  }
    public void update() {  }
    public boolean shouldPlay(zombie.iso.IsoGridSquare p0) { return false; }
    public int getExistingSlot(zombie.iso.IsoGridSquare p0) { return 0; }
    public void stopNotPlaying(long p0) {  }
    public static class Slot {
        long soundTime;
        zombie.iso.IsoGridSquare square;
        boolean playing;
        zombie.audio.BaseSoundEmitter emitter;
        long instance;
        public Slot() { }
        public void playSound(zombie.iso.IsoGridSquare p0) {  }
        public void stopPlaying() {  }
    }
}
