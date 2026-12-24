package zombie;

/** Bridge-provided stock frame-rate tracker for the PZ:RE fork. */
public final class FPSTracking {
    private final double[] lastFps = new double[120];
    private int lastFpsCount;
    private long timeAtLastUpdate;
    private final long[] last10 = new long[10];
    private int last10index;

    public FPSTracking() {
    }

    public void init() {
        timeAtLastUpdate = System.nanoTime();
    }

    public long frameStep() {
        updateFPS(System.nanoTime());
        return 0L;
    }

    public void updateFPS(long now) {
        timeAtLastUpdate = now;
        last10[last10index] = now;
        last10index = (last10index + 1) % last10.length;
    }

    public double getAverageFPS() { return 0.0; }
}
