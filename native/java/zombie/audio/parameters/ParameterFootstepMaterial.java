package zombie.audio.parameters;

/** Bridge-provided stock surface for the PZ:RE fork (generated from stock signatures). */
public class ParameterFootstepMaterial extends zombie.audio.FMODLocalParameter {
    private final zombie.characters.IsoGameCharacter character = null;
    public ParameterFootstepMaterial(zombie.characters.IsoGameCharacter p0) { super(null); }
    public float calculateCurrentValue() { return 0; }
    public void setCurrentValue(float p0) {  }
    public void startEventInstance(long p0) {  }
    public void stopEventInstance(long p0) {  }
    public enum FootstepMaterial {
        Upstairs, BrokenGlass, Concrete, Grass, Gravel, Puddle, Snow, Wood, Carpet, Dirt, Sand, Ceramic, Metal;
    }
}
