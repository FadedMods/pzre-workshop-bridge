package zombie.iso;

import pzre.bridge.NativePopulation.ChunkSamples;

/** A view of the native density bytes for one map cell. */
public final class LotHeader {
    private final ChunkSamples density;
    private final int cell;

    LotHeader(ChunkSamples density, int cell) {
        this.density = density;
        this.cell = cell;
    }

    public static int getZombieIntensityForChunk(LotHeader lot, int x, int y) {
        if (lot == null || x < 0 || y < 0 || x >= ChunkSamples.CHUNKS_PER_AXIS || y >= ChunkSamples.CHUNKS_PER_AXIS)
            return -1;
        return lot.density.sampleInCell(lot.cell, x, y);
    }

    public int maxLevel;
    public int minLevel;
    public java.util.ArrayList tilesUsed;
}
