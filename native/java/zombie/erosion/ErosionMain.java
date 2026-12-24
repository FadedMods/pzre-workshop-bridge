package zombie.erosion;

/** Bridge-provided stock surface for the PZ:RE fork (generated from stock signatures). */
public class ErosionMain {
    private zombie.erosion.utils.Noise2D noiseMain;
    private zombie.erosion.utils.Noise2D noiseMoisture;
    private zombie.erosion.utils.Noise2D noiseMinerals;
    private static int[][] soilTable;
    private static final ErosionMain INSTANCE = new ErosionMain();
    private final zombie.erosion.season.ErosionSeason seasons = new zombie.erosion.season.ErosionSeason();
    public ErosionMain() { }
    public int getEtick() { return 0; }
    public static zombie.erosion.ErosionMain getInstance() { return INSTANCE; }
    public zombie.erosion.season.ErosionSeason getSeasons() { return seasons; }
}
