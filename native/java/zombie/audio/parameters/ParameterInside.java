package zombie.audio.parameters;

/** Bridge-provided stock surface for the PZ:RE fork (generated from stock signatures). */
public class ParameterInside extends zombie.audio.FMODGlobalParameter {
    private static final zombie.audio.parameters.ParameterInside.FloodFill floodFill = null;
    static {};
    public ParameterInside() { super(null); }
    public float calculateCurrentValue() { return 0; }
    public static void renderDebug() {  }
    public float calculateInsideFraction(int p0, zombie.iso.IsoGridSquare p1) { return 0; }
    public static void calculateFloodFill() {  }
    public static boolean isAdjacentToReachableSquare(zombie.iso.IsoGridSquare p0, boolean p1) { return false; }
    public void setCurrentValue(float p0) {  }
    public void startEventInstance(long p0) {  }
    public void stopEventInstance(long p0) {  }
    public static class FloodFill {
        private zombie.iso.IsoChunkMap chunkMap;
        private zombie.iso.IsoGridSquare start;
        private static final int FLOOD_SIZE = 0;
        private final zombie.core.utils.BooleanGrid visited = null;
        private final zombie.core.utils.BooleanGrid outsideAdjacent = null;
        private final java.util.ArrayDeque<?> stack = null;
        private final java.util.ArrayList<?> choices = null;
        public FloodFill() { }
        public void calculate(int p0, zombie.iso.IsoGridSquare p1) {  }
        public boolean shouldVisit(int p0, int p1, int p2, int p3, zombie.iso.IsoDirections p4) { return false; }
        public void push(int p0, int p1) {  }
        public zombie.iso.IsoGridSquare pop() { return null; }
        public int gridX(int p0) { return 0; }
        public int gridY(int p0) { return 0; }
        public boolean isOutsideAdjacent(int p0, int p1) { return false; }
        public void reset() {  }
    }
}
