package zombie.audio.parameters;

/** Bridge-provided stock surface for the PZ:RE fork (generated from stock signatures). */
public class ParameterOverlapFoliageType extends zombie.audio.FMODLocalParameter {
    private final zombie.characters.IsoGameCharacter character = null;
    public ParameterOverlapFoliageType(zombie.characters.IsoGameCharacter p0) { super(null); }
    public float calculateCurrentValue() { return 0; }
    public void setCurrentValue(float p0) {  }
    public void startEventInstance(long p0) {  }
    public void stopEventInstance(long p0) {  }
    public enum FoliageType {
        None, Bush;
    }
}
