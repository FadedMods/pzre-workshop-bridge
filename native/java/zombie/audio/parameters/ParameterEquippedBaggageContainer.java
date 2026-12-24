package zombie.audio.parameters;

/** Bridge-provided stock surface for the PZ:RE fork (generated from stock signatures). */
public class ParameterEquippedBaggageContainer extends zombie.audio.FMODLocalParameter {
    private final zombie.characters.IsoGameCharacter character = null;
    private zombie.audio.parameters.ParameterEquippedBaggageContainer.ContainerType containerType;
    public ParameterEquippedBaggageContainer(zombie.characters.IsoGameCharacter p0) { super(null); }
    public float calculateCurrentValue() { return 0; }
    public void setContainerType(zombie.audio.parameters.ParameterEquippedBaggageContainer.ContainerType p0) {  }
    public void setContainerType(java.lang.String p0) {  }
    public void setCurrentValue(float p0) {  }
    public void startEventInstance(long p0) {  }
    public void stopEventInstance(long p0) {  }
    public enum ContainerType {
        None, HikingBag, DuffleBag, PlasticBag, SchoolBag, ToteBag, GarbageBag;
    }
}
