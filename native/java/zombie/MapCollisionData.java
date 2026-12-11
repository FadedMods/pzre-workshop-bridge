package zombie;

import java.util.ArrayDeque;
import java.util.HashSet;
import pzre.bridge.NativePopulation;
import pzre.bridge.NativePopulation.ChunkSamples;

/** Fork navigation metadata consulted by the population worker. */
public final class MapCollisionData {
    public static final MapCollisionData instance = new MapCollisionData();
    public final Object renderLock = new Object();
    private static final int TILES_PER_SAMPLE = 8;
    private static final int PRESENT = 0x10;
    private static final int MAX_VISITED = 4096;
    private static final int[] STEP_X = {0, 1, 0, -1};
    private static final int[] STEP_Y = {-1, 0, 1, 0};
    private volatile ChunkSamples navigation;

    public boolean beginWorld(long world) {
        byte[] snapshot = NativePopulation.navigationMap(world);
        this.navigation = snapshot == null ? null : new ChunkSamples(snapshot);
        return this.navigation != null;
    }

    public void stop() { navigation = null; }

    private record Chunk(int x, int y) {}

    private static boolean present(int sample) { return sample >= 0 && (sample & PRESENT) != 0; }

    private static int n_pathTask(int x1, int y1, int x2, int y2, int[] path) {
        ChunkSamples map = instance.navigation;
        var start = new Chunk(Math.floorDiv(x1, TILES_PER_SAMPLE), Math.floorDiv(y1, TILES_PER_SAMPLE));
        var goal = new Chunk(Math.floorDiv(x2, TILES_PER_SAMPLE), Math.floorDiv(y2, TILES_PER_SAMPLE));
        if (map == null || !present(map.sample(start.x, start.y)) || !present(map.sample(goal.x, goal.y))) return -1;

        var queue = new ArrayDeque<Chunk>();
        var visited = new HashSet<Chunk>();
        queue.add(start);
        visited.add(start);
        while (!queue.isEmpty()) {
            Chunk node = queue.removeFirst();
            if (node.equals(goal)) {
                if (path != null && path.length >= 2) {
                    path[0] = x2;
                    path[1] = y2;
                }
                return 3; // PZPopMan's reached-target result.
            }
            if (visited.size() >= MAX_VISITED) continue;
            int edges = map.sample(node.x, node.y);
            for (int i = 0; i < STEP_X.length; i++) {
                if ((edges & (1 << i)) == 0) continue;
                var next = new Chunk(node.x + STEP_X[i], node.y + STEP_Y[i]);
                if (present(map.sample(next.x, next.y)) && visited.add(next)) queue.addLast(next);
            }
        }
        return -1;
    }
}
