package zombie.erosion.categories;

import java.util.ArrayList;

/** Bridge-provided stock plant erosion category for the PZ:RE fork. */
public class NaturePlants extends ErosionCategory {
    public int[][] soilRef;
    public int[] spawnChance;
    public ArrayList objs;
    public PlantInit[] plants;

    public NaturePlants() {
    }

    /** Stock plant spawn definition. */
    public static class PlantInit {
        public String name;
        public String tilesetName;

        public PlantInit() {
        }
    }
}
