package zombie.gameStates;

import java.io.IOException;
import java.nio.file.Files;
import java.nio.file.Path;
import java.util.HashMap;
import java.util.HashSet;
import java.util.List;
import java.util.Map;

/** Stock mod directory lookups for the layers selected by the launcher. */
public final class ChooseGameInfo {
    private static volatile java.util.Map<String, Mod> selected = java.util.Map.of();

    private ChooseGameInfo() {}

    public static final class Mod {
        private final String id;
        private final Path root;
        private final Path version;

        private Mod(String id, Path root, Path version) {
            this.id = id;
            this.root = root;
            this.version = version;
        }

        public String getId() { return id; }
        public String getDir() { return root.toString(); }
        public String getVersionDir() { return version.toString(); }
        public String getCommonDir() { return root.resolve("common").toString(); }
    
        public zombie.ZomboidFileSystem.PZModFolder baseFile;
        public java.lang.String getModVersion() { return null; }
        public java.lang.String getName() { return null; }
        public java.util.ArrayList getRequire() { return null; }
        public zombie.core.GameVersion getVersionMax() { return null; }
        public zombie.core.GameVersion getVersionMin() { return null; }
}

    public static void setBridgeLayers(List<String> activeIds, List<Path> mediaRoots) {
        var active = new HashSet<>(activeIds);
        var mods = new HashMap<String, Mod>();
        for (Path media : mediaRoots) {
            Path layer = media.toAbsolutePath().normalize().getParent();
            if (layer == null || layer.getParent() == null) continue;
            Path root = layer.getParent();
            String id = idFromManifest(layer, root);
            if (!active.contains(id)) continue;
            if (layer.getFileName().toString().equalsIgnoreCase("common")) {
                mods.putIfAbsent(id, new Mod(id, root, layer));
            } else {
                mods.put(id, new Mod(id, root, layer));
            }
        }
        selected = java.util.Map.copyOf(mods);
    }

    private static String idFromManifest(Path layer, Path root) {
        for (Path directory : List.of(layer, root.resolve("common"), root)) {
            Path manifest = directory.resolve("mod.info");
            if (!Files.isRegularFile(manifest)) continue;
            try {
                String id = "";
                for (String line : Files.readAllLines(manifest)) {
                    int separator = line.indexOf('=');
                    if (separator > 0 && line.substring(0, separator).replace("\uFEFF", "").strip().equalsIgnoreCase("id"))
                        id = line.substring(separator + 1).strip();
                }
                if (!id.isEmpty()) return id;
            } catch (IOException unreadable) {
                System.err.println("Could not read selected mod metadata " + manifest + ": " + unreadable.getMessage());
            }
        }
        return "";
    }

    public static Mod getModDetails(String id) { return id == null ? null : selected.get(id); }

    public static class Map {
        public Map() { }
    }

    public static class PackFile {
        public PackFile() { }
    }

    public static class TileDef {
        public TileDef() { }
    }
}
