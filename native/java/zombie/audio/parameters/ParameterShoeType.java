package zombie.audio.parameters;

/** Bridge-provided stock surface for the PZ:RE fork (generated from stock signatures). */
public class ParameterShoeType extends zombie.audio.FMODLocalParameter {
    private static final zombie.core.skinnedmodel.visual.ItemVisuals tempItemVisuals = null;
    private final zombie.characters.IsoGameCharacter character = null;
    private zombie.audio.parameters.ParameterShoeType.ShoeType shoeType;
    static {};
    public ParameterShoeType(zombie.characters.IsoGameCharacter p0) { super(null); }
    public float calculateCurrentValue() { return 0; }
    public void setShoeType(zombie.audio.parameters.ParameterShoeType.ShoeType p0) {  }
    public void setCurrentValue(float p0) {  }
    public void startEventInstance(long p0) {  }
    public void stopEventInstance(long p0) {  }
    public enum ShoeType {
        Barefoot, Boots, FlipFlops, Shoes, Slippers, Sneakers;
    }
}
