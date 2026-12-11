package zombie.iso;

/** Read-only population density for a chunk from the map's baked metadata. */
public final class IsoMetaChunk {
    private static final IsoMetaChunk[] DENSITIES = new IsoMetaChunk[256];
    static {
        for (int density = 0; density < DENSITIES.length; density++)
            DENSITIES[density] = new IsoMetaChunk(density);
    }

    private final int density;

    private IsoMetaChunk(int density) { this.density = density; }

    static IsoMetaChunk forDensity(int density) { return DENSITIES[density]; }

    public int getUnadjustedZombieIntensity() { return density; }
}
