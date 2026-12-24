package zombie.iso;

import pzre.bridge.NativePopulation;
import pzre.bridge.NativePopulation.ChunkSamples;

/** World metadata grid consulted when population simulation starts. */
public final class IsoMetaGrid {
    public int minX;
    public int maxX;
    public int minY;
    public int maxY;
    private final ChunkSamples density;
    private final IsoMetaCell[] cells;

    public IsoMetaGrid() { this(null); }

    static IsoMetaGrid forWorld(long world) {
        try {
            byte[] snapshot = NativePopulation.densityMap(world);
            return snapshot == null ? null : new IsoMetaGrid(snapshot);
        } catch (UnsatisfiedLinkError e) {
            return null;
        }
    }

    IsoMetaGrid(byte[] snapshot) {
        density = snapshot == null ? null : new ChunkSamples(snapshot);
        cells = new IsoMetaCell[density == null ? 0 : density.cells];
    }

    public int getMinX() { return density == null ? 0 : density.minX; }
    public int getMaxX() { return density == null ? -1 : density.maxX; }
    public int getMinY() { return density == null ? 0 : density.minY; }
    public int getMaxY() { return density == null ? -1 : density.maxY; }

    public IsoMetaCell getCellData(int x, int y) {
        int index = density == null ? -1 : density.cellIndex(x, y);
        if (index < 0) return null;
        IsoMetaCell cell = cells[index];
        if (cell == null) {
            cell = new IsoMetaCell(new LotHeader(density, index));
            cells[index] = cell;
        }
        return cell;
    }

    public IsoMetaChunk getChunkData(int x, int y) {
        int sample = density == null ? -1 : density.sample(x, y);
        return sample < 0 ? null : IsoMetaChunk.forDensity(sample);
    }

    public java.util.ArrayList getBuildings() { return new java.util.ArrayList(); }
    public zombie.iso.IsoMetaCell getCell(int p0, int p1) { return null; }
    public zombie.iso.RoomDef getEmptyOutsideAt(int p0, int p1, int p2) { return null; }
    public zombie.iso.RoomDef getRoomAt(int p0, int p1, int p2) { return null; }
    public zombie.iso.zones.Zone getZoneAt(int p0, int p1, int p2) { return null; }
    public java.util.ArrayList getZonesAt(int p0, int p1, int p2, java.util.ArrayList p3) { return p3 != null ? p3 : new java.util.ArrayList(); }
}
