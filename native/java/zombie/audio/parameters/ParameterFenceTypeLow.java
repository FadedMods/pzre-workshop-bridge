package zombie.audio.parameters;

/** Bridge-provided stock surface for the PZ:RE fork (generated from stock signatures). */
public class ParameterFenceTypeLow extends zombie.audio.FMODLocalParameter {
    public ParameterFenceTypeLow() { super(null); }
    public float calculateCurrentValue() { return 0; }
    public void setCurrentValue(float p0) {  }
    public void startEventInstance(long p0) {  }
    public void stopEventInstance(long p0) {  }
    public enum FenceType {
        WOOD, METAL, SANDBAG, GRAVELBAG, BARBWIRE, ROADBLOCK, METAL_GATE;
        public java.lang.String getName() { return null; }
        public int getValue() { return 0; }
        public zombie.audio.parameters.ParameterFenceTypeLow.FenceType fromString(java.lang.String p0, zombie.audio.parameters.ParameterFenceTypeLow.FenceType p1) { return null; }
    }
}
