package zombie.audio.parameters;

/** Bridge-provided stock surface for the PZ:RE fork (generated from stock signatures). */
public class ParameterMusicActionStyle extends zombie.audio.FMODGlobalParameter {
    public ParameterMusicActionStyle() { super(null); }
    public float calculateCurrentValue() { return 0; }
    public void setCurrentValue(float p0) {  }
    public void startEventInstance(long p0) {  }
    public void stopEventInstance(long p0) {  }
    public enum State {
        Official, Legacy;
    }
}
