package zombie.iso;

/** The native school simulation supplies abundance, timing and ripple coordinates. */
public final class FishSchoolManager {
    public int getCurrentGameTimeInMinutes() { return 0; }
    private static final gnu.trove.map.hash.TLongObjectHashMap chumPoints =
        new gnu.trove.map.hash.TLongObjectHashMap();
    private static final gnu.trove.map.hash.TLongIntHashMap noiseFishPointDisabler =
        new gnu.trove.map.hash.TLongIntHashMap();
    private final java.util.ArrayList<int[]> noFishZones = new java.util.ArrayList<>();
    private static final FishSchoolManager INSTANCE = new FishSchoolManager();
    private final ThreadLocal<Ripple> activeRipple = new ThreadLocal<>();

        private int seed;

    public boolean isFishPoint(int x, int y) { return false; }

    public FishSchoolManager() {}

    public static FishSchoolManager getInstance() {
        return INSTANCE;
    }

    public double getFishAbundance(int x, int y) {
        return NativeFishing.fishAbundance(x, y);
    }

    public double getTrashAbundance(int x, int y) {
        return NativeFishing.trashAbundance(x, y);
    }

    public void update() {
        if (activeRipple.get() != null)
            generateSplashes();
    }

    static void dispatch(long world, int x, int y, boolean bigSplash) {
        INSTANCE.activeRipple.set(new Ripple(world, x, y, bigSplash));
        try {
            INSTANCE.update();
        } finally {
            INSTANCE.activeRipple.remove();
        }
    }

    private void generateSplashes() {
        var ripple = activeRipple.get();
        var chunk = IsoChunk.at(ripple.world(), Math.floorDiv(ripple.x(), IsoChunk.SIZE),
            Math.floorDiv(ripple.y(), IsoChunk.SIZE));
        if (chunk != null && (chunk.IsOnScreen(true) || chunk.getRenderLevels(0).isOnScreen(0)))
            generateSplashInRadius(ripple.x(), ripple.y(), 0.0f);
    }

    private void generateSplashInRadius(int x, int y, float radius) {
        // The native school scheduler has already picked one square in the school's radius.
        var ripple = activeRipple.get();
        var square = IsoGridSquare.at(ripple.world(), x, y, 0);
        if (square != null)
            square.startWaterSplash(ripple.bigSplash());
    }

    private record Ripple(long world, int x, int y, boolean bigSplash) {}

    public void addSoundNoise(int p0, int p1, int p2) {  }
}
