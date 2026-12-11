package pzre.bridge;

import java.nio.BufferUnderflowException;
import java.nio.ByteBuffer;
import java.nio.ByteOrder;
import java.util.ArrayList;
import java.util.List;

/** Static town tiles sampled from the fork's renderer and decoded chunk stream. */
public final class NativeWorld {
    public static final int TILES_PER_CHUNK = 8;

    private NativeWorld() {}

    /** Enables native capture on a mapped build. Call during mod startup to include the first chunks. */
    public static native boolean enableCapture();

    /** Routes each ef4deb575 town draw through IsoCell.render on the original render thread. */
    public static native boolean enableCellRendering();

    public static native String saveName();
    public static native String saveDirectory();

    /** Camera coordinates in world tiles and the cached chunk payloads within eight chunks. */
    public record Snapshot(long sequence, float cameraX, float cameraY, float zoom, List<Chunk> chunks) {}

    /** One floor at a local tile coordinate, with sprite IDs in the recorded stack order. */
    public record Tile(int localX, int localY, int z, List<Integer> spriteIds) {}

    public static final class Chunk {
        private final int x;
        private final int y;
        private final ByteBuffer records;

        private Chunk(int x, int y, ByteBuffer records) {
            this.x = x;
            this.y = y;
            this.records = records;
        }

        public int x() { return x; }
        public int y() { return y; }

        /** A read-only view of the decoded TWK4 tile payload in its original little-endian layout. */
        public ByteBuffer records() {
            return records.asReadOnlyBuffer().order(ByteOrder.LITTLE_ENDIAN);
        }

        /** Decodes the column and floor records from the fork's TWK4 stream. */
        public List<Tile> tiles() {
            ByteBuffer input = records();
            var tiles = new ArrayList<Tile>();
            try {
                int columns = Short.toUnsignedInt(input.getShort());
                if (columns > TILES_PER_CHUNK * TILES_PER_CHUNK)
                    throw new IllegalStateException("Invalid TWK4 column count");
                for (int column = 0; column < columns; column++) {
                    int xy = Byte.toUnsignedInt(input.get());
                    if (xy >= TILES_PER_CHUNK * TILES_PER_CHUNK)
                        throw new IllegalStateException("Invalid TWK4 tile coordinate");
                    int floors = Byte.toUnsignedInt(input.get());
                    for (int floor = 0; floor < floors; floor++) {
                        int z = input.get();
                        // The layer header contains six bytes of properties and room metadata.
                        input.getShort();
                        input.getInt();
                        int sprites = Short.toUnsignedInt(input.getShort());
                        if (sprites > input.remaining() / Short.BYTES)
                            throw new IllegalStateException("Truncated TWK4 sprite stack");
                        var ids = new ArrayList<Integer>(sprites);
                        for (int sprite = 0; sprite < sprites; sprite++) {
                            ids.add(Short.toUnsignedInt(input.getShort()));
                        }
                        tiles.add(new Tile(xy % TILES_PER_CHUNK, xy / TILES_PER_CHUNK, z, List.copyOf(ids)));
                    }
                }
                if (input.hasRemaining())
                    throw new IllegalStateException("Trailing data in TWK4 tile records");
            } catch (BufferUnderflowException error) {
                throw new IllegalStateException("Truncated TWK4 tile records", error);
            }
            return List.copyOf(tiles);
        }
    }

    /** Returns the latest town frame after the given sequence, or null if there is no new frame. */
    public static Snapshot captureAfter(long sequence) {
        if (sequence < 0)
            throw new IllegalArgumentException("World frame sequence cannot be negative");
        byte[] bytes = captureBytes(sequence);
        if (bytes == null)
            return null;

        ByteBuffer input = ByteBuffer.wrap(bytes).order(ByteOrder.LITTLE_ENDIAN);
        long frame = input.getLong();
        float x = input.getFloat();
        float y = input.getFloat();
        float zoom = input.getFloat();
        int count = input.getInt();
        var chunks = new ArrayList<Chunk>(count);
        for (int i = 0; i < count; i++) {
            int chunkX = input.getInt();
            int chunkY = input.getInt();
            int size = input.getInt();
            chunks.add(new Chunk(chunkX, chunkY, input.slice(input.position(), size)));
            input.position(input.position() + size);
        }
        return new Snapshot(frame, x, y, zoom, List.copyOf(chunks));
    }

    private static native byte[] captureBytes(long sequence);
}
