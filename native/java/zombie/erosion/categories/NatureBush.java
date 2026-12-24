package zombie.erosion.categories;

import java.util.ArrayList;

/** Bridge-provided stock bush erosion category for the PZ:RE fork. */
public class NatureBush extends ErosionCategory {
    public int[][] soilRef;
    public ArrayList objs;
    public int[] spawnChance;
    public BushInit[] bush;

    public NatureBush() {
    }

    /** Stock bush spawn definition. */
    public static class BushInit {
        public String name;
        public String tilesetName;

        public BushInit() {
        }
    }
}
