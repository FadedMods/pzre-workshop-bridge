package zombie.tileDepth;

import java.io.BufferedReader;
import java.io.IOException;
import java.nio.charset.StandardCharsets;
import java.nio.file.Files;
import java.nio.file.Path;
import java.util.HashMap;
import java.util.Map;

/** Bridge-provided stock depth texture assignment table backed by media/tileDepthTextureAssignments.txt. */
public class TileDepthTextureAssignmentManager {
    private static final TileDepthTextureAssignmentManager INSTANCE = new TileDepthTextureAssignmentManager();

    private volatile boolean loaded;
    private Map<String, String> assignments = Map.of();

    public TileDepthTextureAssignmentManager() { }

    public static TileDepthTextureAssignmentManager getInstance() { return INSTANCE; }

    public String getAssignedTileName(String modID, String tileName) {
        if (tileName == null || tileName.isEmpty()) return null;
        ensureLoaded();
        return assignments.get(tileName);
    }

    private void ensureLoaded() {
        if (loaded) return;
        synchronized (this) {
            if (loaded) return;
            Path path = TileGeometryManager.resolveFile("tileDepthTextureAssignments.txt");
            if (path != null && Files.isRegularFile(path)) {
                Map<String, String> map = new HashMap<>(16384);
                try (BufferedReader br = Files.newBufferedReader(path, StandardCharsets.UTF_8)) {
                    String line;
                    while ((line = br.readLine()) != null) {
                        int eq = line.indexOf('=');
                        if (eq <= 0) continue;
                        String k = line.substring(0, eq).trim();
                        if ("VERSION".equals(k)) continue;
                        String v = line.substring(eq + 1).trim();
                        if (v.endsWith(",")) v = v.substring(0, v.length() - 1).trim();
                        if (!k.isEmpty() && !v.isEmpty()) map.put(k, v);
                    }
                } catch (IOException e) {
                    System.err.println("[PZ:RE] TileDepthTextureAssignmentManager failed: " + e.getMessage());
                }
                assignments = map;
                System.out.println("[PZ:RE] TileDepthTextureAssignmentManager loaded " + map.size() + " assignments");
            }
            loaded = true;
        }
    }

    public static class ModData {
        public ModData() { }
    }
}
