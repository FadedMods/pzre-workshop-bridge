package zombie.audio;

/** Bridge-provided stock surface for the PZ:RE fork (generated from stock signatures). */
public class SoundInstanceLimiter {
    private static final zombie.popman.ObjectPool<?> pool = null;
    private static final zombie.audio.SoundInstanceLimiter.DistanceComparator distanceComparator = null;
    private final java.util.Map<?, ?> groups = null;
    static {};
    public SoundInstanceLimiter() { }
    public void startFrame() {  }
    public void getActiveGroups(java.util.List p0) {  }
    public void register(java.lang.Object p0, java.lang.String p1, float p2, float p3, float p4) {  }
    public boolean isClosest(java.lang.Object p0, java.lang.String p1) { return false; }
    public static class DistanceComparator implements java.util.Comparator {
        public DistanceComparator() { }
        public int compare(zombie.audio.SoundInstanceLimiter.SoundInstance p0, zombie.audio.SoundInstanceLimiter.SoundInstance p1) { return 0; }
        public int compare(java.lang.Object p0, java.lang.Object p1) { return 0; }
    }
    public static class SoundInstance {
        java.lang.Object object;
        float x;
        float y;
        float z;
        public SoundInstance() { }
        public zombie.audio.SoundInstanceLimiter.SoundInstance set(java.lang.Object p0, float p1, float p2, float p3) { return null; }
    }
    public static class SoundInstanceGroup {
        java.lang.String soundName;
        final java.util.List<?> instances = null;
        public SoundInstanceGroup(java.lang.String p0) { }
        public void startFrame() {  }
        public zombie.audio.SoundInstanceLimiter.SoundInstance findObject(java.lang.Object p0) { return null; }
        public void register(java.lang.Object p0, float p1, float p2, float p3) {  }
        public void sortByDistance(zombie.audio.SoundInstanceLimiter.DistanceComparator p0) {  }
        public boolean isClosest(java.lang.Object p0) { return false; }
    }
}
