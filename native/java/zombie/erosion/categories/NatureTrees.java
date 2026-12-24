package zombie.erosion.categories;

import java.util.ArrayList;

/** Bridge-provided stock tree erosion category for the PZ:RE fork. */
public class NatureTrees extends ErosionCategory {
    public int[][] soilRef;
    public TreeInit[] trees;
    public int[] spawnChance;
    public ArrayList objs;

    public NatureTrees() {
    }

    /** Stock tree spawn definition. */
    public static class TreeInit {
        public String name;
        public String tilesetName;
        public String jumboTilesetName;
        public String jumboXLTilesetName;
        public String jumboXXLTilesetName;
        public boolean evergreen;

        public TreeInit() {
        }
    }
}
