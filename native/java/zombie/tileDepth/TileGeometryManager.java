package zombie.tileDepth;

import java.io.BufferedReader;
import java.io.IOException;
import java.nio.charset.StandardCharsets;
import java.nio.file.Files;
import java.nio.file.Path;
import java.util.ArrayList;
import java.util.HashMap;
import java.util.Map;
import org.joml.Vector3f;
import pzre.bridge.NativePerspectiveAtlas;

/** Bridge-provided stock tile geometry loader backed by stock media/tileGeometry.txt. */
public class TileGeometryManager {
    private static final TileGeometryManager INSTANCE = new TileGeometryManager();

    private volatile boolean loaded;
    private Map<String, Map<Long, ArrayList<TileGeometryFile.Geometry>>> tilesets = Map.of();

    public TileGeometryManager() { }

    public static TileGeometryManager getInstance() { return INSTANCE; }

    public ArrayList<TileGeometryFile.Geometry> getGeometry(String modID, String tileset, int col, int row) {
        if (tileset == null || tileset.isEmpty()) return null;
        ensureLoaded();
        Map<Long, ArrayList<TileGeometryFile.Geometry>> set = tilesets.get(tileset);
        if (set == null) return null;
        return set.get(key(col, row));
    }

    private static long key(int col, int row) {
        return (((long) col) << 32) | (row & 0xFFFFFFFFL);
    }

    private void ensureLoaded() {
        if (loaded) return;
        synchronized (this) {
            if (loaded) return;
            Path path = resolveFile("tileGeometry.txt");
            if (path != null && Files.isRegularFile(path)) {
                long t0 = System.nanoTime();
                Map<String, Map<Long, ArrayList<TileGeometryFile.Geometry>>> parsed = parse(path);
                tilesets = parsed;
                int tileCount = 0;
                for (Map<Long, ArrayList<TileGeometryFile.Geometry>> m : parsed.values()) tileCount += m.size();
                long ms = (System.nanoTime() - t0) / 1_000_000L;
                System.out.println("[PZ:RE] TileGeometryManager loaded " + parsed.size()
                        + " tilesets (" + tileCount + " tiles) from " + path + " in " + ms + " ms");
            }
            loaded = true;
        }
    }

    static Path resolveFile(String name) {
        try {
            String media = NativePerspectiveAtlas.mediaPath(name);
            if (media != null && !media.isEmpty()) {
                Path p = Path.of(media);
                if (Files.isRegularFile(p)) return p;
            }
        } catch (Throwable ignored) {}
        String gameRoot = System.getProperty("fjl.game.root");
        if (gameRoot != null && !gameRoot.isEmpty()) {
            Path p = Path.of(gameRoot, "media", name);
            if (Files.isRegularFile(p)) return p;
        }
        return null;
    }

    private static Map<String, Map<Long, ArrayList<TileGeometryFile.Geometry>>> parse(Path path) {
        Map<String, Map<Long, ArrayList<TileGeometryFile.Geometry>>> result = new HashMap<>(256);
        int version = 2;
        float scale = 1.0f / 10000.0f;

        String currentTilesetName = null;
        Map<Long, ArrayList<TileGeometryFile.Geometry>> currentTileset = null;
        int tileCol = -1, tileRow = -1;
        ArrayList<TileGeometryFile.Geometry> currentTileGeoms = null;

        int blockKind = 0; // 0=none, 1=box, 2=cylinder, 3=polygon, 4=properties
        TileGeometryFile.Box box = null;
        TileGeometryFile.Cylinder cyl = null;
        TileGeometryFile.Polygon poly = null;
        boolean polyHasRotate = false;

        int depth = 0;
        String pendingBlock = null;

        try (BufferedReader br = Files.newBufferedReader(path, StandardCharsets.UTF_8)) {
            String raw;
            while ((raw = br.readLine()) != null) {
                String line = stripComments(raw).trim();
                if (line.isEmpty()) continue;

                if (line.equals("{")) {
                    depth++;
                    if ("tileset".equals(pendingBlock)) {
                        currentTilesetName = null;
                        currentTileset = new HashMap<>();
                    } else if ("tile".equals(pendingBlock)) {
                        tileCol = -1;
                        tileRow = -1;
                        currentTileGeoms = new ArrayList<>(2);
                    } else if ("box".equals(pendingBlock)) {
                        blockKind = 1;
                        box = new TileGeometryFile.Box();
                    } else if ("cylinder".equals(pendingBlock)) {
                        blockKind = 2;
                        cyl = new TileGeometryFile.Cylinder();
                    } else if ("polygon".equals(pendingBlock)) {
                        blockKind = 3;
                        poly = new TileGeometryFile.Polygon();
                        polyHasRotate = false;
                    } else if ("properties".equals(pendingBlock)) {
                        blockKind = 4;
                    }
                    pendingBlock = null;
                    continue;
                }

                if (line.equals("}")) {
                    if (blockKind == 1 && box != null && currentTileGeoms != null) {
                        currentTileGeoms.add(box);
                        box = null;
                        blockKind = 0;
                    } else if (blockKind == 2 && cyl != null && currentTileGeoms != null) {
                        currentTileGeoms.add(cyl);
                        cyl = null;
                        blockKind = 0;
                    } else if (blockKind == 3 && poly != null && currentTileGeoms != null) {
                        if (!polyHasRotate) {
                            if (poly.plane == TileGeometryFile.Plane.XZ) poly.rotate.set(90f, 0f, 0f);
                            else if (poly.plane == TileGeometryFile.Plane.YZ) poly.rotate.set(0f, 270f, 0f);
                            else poly.rotate.set(0f, 0f, 0f);
                        }
                        currentTileGeoms.add(poly);
                        poly = null;
                        blockKind = 0;
                    } else if (blockKind == 4) {
                        blockKind = 0;
                    } else if (depth == 3 && currentTileGeoms != null) {
                        if (currentTileset != null && tileCol >= 0 && tileRow >= 0 && !currentTileGeoms.isEmpty()) {
                            currentTileset.put(key(tileCol, tileRow), currentTileGeoms);
                        }
                        currentTileGeoms = null;
                    } else if (depth == 2 && currentTileset != null) {
                        if (currentTilesetName != null && !currentTileset.isEmpty()) {
                            result.put(currentTilesetName, currentTileset);
                        }
                        currentTileset = null;
                        currentTilesetName = null;
                    }
                    depth = Math.max(0, depth - 1);
                    pendingBlock = null;
                    continue;
                }

                int eq = line.indexOf('=');
                if (eq < 0) {
                    pendingBlock = line;
                    continue;
                }

                String k = line.substring(0, eq).trim();
                String v = line.substring(eq + 1).trim();
                if (v.endsWith(",")) v = v.substring(0, v.length() - 1).trim();

                if (depth == 1 && "VERSION".equals(k)) {
                    try {
                        version = Integer.parseInt(v);
                        scale = (version >= 2) ? (1.0f / 10000.0f) : 1.0f;
                    } catch (NumberFormatException ignored) {}
                } else if (depth == 2 && "name".equals(k)) {
                    currentTilesetName = v;
                } else if (depth == 3 && "xy".equals(k)) {
                    int xIdx = v.indexOf('x');
                    if (xIdx > 0) {
                        try {
                            tileCol = Integer.parseInt(v.substring(0, xIdx).trim());
                            tileRow = Integer.parseInt(v.substring(xIdx + 1).trim());
                        } catch (NumberFormatException ignored) {}
                    }
                } else if (blockKind == 1 && box != null) {
                    switch (k) {
                        case "translate" -> parseVec3(v, scale, box.translate);
                        case "rotate" -> parseVec3(v, scale, box.rotate);
                        case "min" -> parseVec3(v, scale, box.min);
                        case "max" -> parseVec3(v, scale, box.max);
                        default -> {}
                    }
                } else if (blockKind == 2 && cyl != null) {
                    switch (k) {
                        case "translate" -> parseVec3(v, scale, cyl.translate);
                        case "rotate" -> parseVec3(v, scale, cyl.rotate);
                        case "radius1" -> cyl.radius1 = parseFloat(v, scale);
                        case "radius2" -> cyl.radius2 = parseFloat(v, scale);
                        case "height" -> cyl.height = parseFloat(v, scale);
                        default -> {}
                    }
                } else if (blockKind == 3 && poly != null) {
                    switch (k) {
                        case "translate" -> parseVec3(v, scale, poly.translate);
                        case "rotate" -> {
                            parseVec3(v, scale, poly.rotate);
                            polyHasRotate = true;
                        }
                        case "plane" -> {
                            try { poly.plane = TileGeometryFile.Plane.valueOf(v); } catch (IllegalArgumentException ignored) {}
                        }
                        case "points" -> {
                            String[] parts = v.split("\\s+");
                            for (String pt : parts) {
                                int xIdx = pt.indexOf('x');
                                if (xIdx > 0) {
                                    poly.points.add(parseFloat(pt.substring(0, xIdx), scale));
                                    poly.points.add(parseFloat(pt.substring(xIdx + 1), scale));
                                }
                            }
                        }
                        default -> {}
                    }
                }
            }
        } catch (IOException e) {
            System.err.println("[PZ:RE] TileGeometryManager failed reading " + path + ": " + e.getMessage());
        }
        return result;
    }

    private static String stripComments(String s) {
        int i = s.indexOf("/*");
        if (i >= 0) {
            int j = s.indexOf("*/", i + 2);
            s = j >= 0 ? s.substring(0, i) + s.substring(j + 2) : s.substring(0, i);
        }
        int sl = s.indexOf("//");
        return sl >= 0 ? s.substring(0, sl) : s;
    }

    private static float parseFloat(String s, float scale) {
        try {
            return Float.parseFloat(s.trim()) * scale;
        } catch (NumberFormatException e) {
            return 0f;
        }
    }

    private static void parseVec3(String v, float scale, Vector3f out) {
        int a = v.indexOf('x');
        if (a < 0) return;
        int b = v.indexOf('x', a + 1);
        if (b < 0) return;
        out.set(
                parseFloat(v.substring(0, a), scale),
                parseFloat(v.substring(a + 1, b), scale),
                parseFloat(v.substring(b + 1), scale));
    }

    public static class ModData {
        public ModData() { }
    }
}
