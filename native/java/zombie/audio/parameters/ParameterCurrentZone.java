package zombie.audio.parameters;

/** Bridge-provided stock surface for the PZ:RE fork (generated from stock signatures). */
public class ParameterCurrentZone extends zombie.audio.FMODLocalParameter {
    private final zombie.iso.IsoObject object = null;
    private zombie.iso.zones.Zone metaZone;
    private zombie.audio.parameters.ParameterCurrentZone.Zone zone;
    public ParameterCurrentZone(zombie.iso.IsoObject p0) { super(null); }
    public float calculateCurrentValue() { return 0; }
    public void setCurrentValue(float p0) {  }
    public void startEventInstance(long p0) {  }
    public void stopEventInstance(long p0) {  }
    public enum Zone {
        None, DeepForest, Farm, Forest, Nav, Town, TrailerPark, Vegetation;
    }
}
