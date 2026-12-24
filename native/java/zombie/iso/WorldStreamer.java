package zombie.iso;

/** Bridge-provided stock surface for the PZ:RE fork (generated from stock signatures). */
public class WorldStreamer {
    private final java.util.concurrent.ConcurrentLinkedQueue<zombie.iso.IsoChunk> jobQueue =
        new java.util.concurrent.ConcurrentLinkedQueue<>();
    private final java.util.Stack<zombie.iso.IsoChunk> jobList = new java.util.Stack<>();
    public static zombie.iso.WorldStreamer instance = new WorldStreamer();
    public WorldStreamer() { }
    public static class ChunkComparator {
        public ChunkComparator() { }
    }
    public static class ChunkRequest {
        public ChunkRequest() { }
    }
}
