package zombie.audio.parameters;

/** Bridge-provided stock surface for the PZ:RE fork (generated from stock signatures). */
public class ParameterFenceTypeHigh extends zombie.audio.FMODLocalParameter {
    public ParameterFenceTypeHigh() { super(null); }
    public float calculateCurrentValue() { return 0; }
    public void setCurrentValue(float p0) {  }
    public void startEventInstance(long p0) {  }
    public void stopEventInstance(long p0) {  }
    public enum FenceType {
        WOOD, METAL, METAL_GATE;
        public java.lang.String getName() { return null; }
        public int getValue() { return 0; }
        public zombie.audio.parameters.ParameterFenceTypeHigh.FenceType fromString(java.lang.String p0, zombie.audio.parameters.ParameterFenceTypeHigh.FenceType p1) { return null; }
    }
}
