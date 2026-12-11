package pzre.bridge;

import java.nio.ByteBuffer;
import java.nio.ByteOrder;

/** Access to the density map loaded by the active native world. */
public final class NativePopulation {
    private NativePopulation() {}

    public static native byte[] densityMap(long world);
    public static native byte[] navigationMap(long world);
    static native void requestAuthority(boolean selected);
    static native String admission(long world);
    static native boolean finishAuthority(long world, boolean claimed);

    public static final class ChunkSamples {
        public static final int CHUNKS_PER_AXIS = 32;
        private static final int CHUNKS_PER_CELL = CHUNKS_PER_AXIS * CHUNKS_PER_AXIS;
        private static final int BOUNDS_BYTES = 4 * Integer.BYTES;
        private final byte[] snapshot;
        public final int minX, minY, maxX, maxY;
        private final int width;
        public final int cells;

        public ChunkSamples(byte[] snapshot) {
            if (snapshot.length <= BOUNDS_BYTES)
                throw new IllegalArgumentException("Native population map is truncated");
            this.snapshot = snapshot;
            ByteBuffer header = ByteBuffer.wrap(snapshot).order(ByteOrder.LITTLE_ENDIAN);
            minX = header.getInt();
            minY = header.getInt();
            maxX = header.getInt();
            maxY = header.getInt();
            long boxWidth = (long) maxX - minX + 1;
            long boxHeight = (long) maxY - minY + 1;
            int samples = snapshot.length - BOUNDS_BYTES;
            cells = samples / CHUNKS_PER_CELL;
            if (boxWidth <= 0 || boxHeight <= 0 || boxHeight > cells || boxWidth > cells / boxHeight ||
                    boxWidth * boxHeight * CHUNKS_PER_CELL != samples)
                throw new IllegalArgumentException("Native population map has inconsistent bounds");
            width = (int) boxWidth;
        }

        public int cellIndex(int x, int y) {
            return x < minX || x > maxX || y < minY || y > maxY ? -1 : (y - minY) * width + x - minX;
        }

        public int sampleInCell(int cell, int x, int y) {
            return Byte.toUnsignedInt(snapshot[BOUNDS_BYTES + cell * CHUNKS_PER_CELL + y * CHUNKS_PER_AXIS + x]);
        }

        public int sample(int x, int y) {
            int cell = cellIndex(Math.floorDiv(x, CHUNKS_PER_AXIS), Math.floorDiv(y, CHUNKS_PER_AXIS));
            return cell < 0 ? -1 : sampleInCell(cell, Math.floorMod(x, CHUNKS_PER_AXIS), Math.floorMod(y, CHUNKS_PER_AXIS));
        }
    }
}
