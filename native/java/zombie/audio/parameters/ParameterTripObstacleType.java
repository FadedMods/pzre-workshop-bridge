package zombie.audio.parameters;

/** Bridge-provided stock surface for the PZ:RE fork (generated from stock signatures). */
public class ParameterTripObstacleType extends zombie.audio.FMODLocalParameter {
    public ParameterTripObstacleType() { super(null); }
    public float calculateCurrentValue() { return 0; }
    public void setCurrentValue(float p0) {  }
    public void startEventInstance(long p0) {  }
    public void stopEventInstance(long p0) {  }
    public enum ObstacleType {
        WOOD, METAL, SANDBAG, GRAVELBAG, BARBWIRE, TREE, ZOMBIE, COLLIDE_WITH_WALL, METAL_BARS, WINDOW;
        public int getValue() { return 0; }
    }
}
