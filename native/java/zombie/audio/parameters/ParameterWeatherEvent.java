package zombie.audio.parameters;

/** Bridge-provided stock surface for the PZ:RE fork (generated from stock signatures). */
public class ParameterWeatherEvent extends zombie.audio.FMODGlobalParameter {
    private final zombie.audio.parameters.ParameterWeatherEvent.Event event = null;
    public ParameterWeatherEvent() { super(null); }
    public float calculateCurrentValue() { return 0; }
    public void setCurrentValue(float p0) {  }
    public void startEventInstance(long p0) {  }
    public void stopEventInstance(long p0) {  }
    public enum Event {
        None, FreshSnow;
    }
}
