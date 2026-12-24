package zombie.iso.weather;

/** Bridge-provided stock surface for the PZ:RE fork (generated from stock signatures). */
public class ClimateMoon {
    private static final ClimateMoon INSTANCE = new ClimateMoon();
    public ClimateMoon() { }
    public int getCurrentMoonPhase() { return 0; }
    public static zombie.iso.weather.ClimateMoon getInstance() { return INSTANCE; }
    public float getMoonFloat() { return 0.5f; }
}
