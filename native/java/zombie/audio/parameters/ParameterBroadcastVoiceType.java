package zombie.audio.parameters;

/** Bridge-provided stock surface for the PZ:RE fork (generated from stock signatures). */
public class ParameterBroadcastVoiceType extends zombie.audio.FMODLocalParameter {
    private zombie.audio.parameters.ParameterBroadcastVoiceType.BroadcastVoiceType voiceType;
    public ParameterBroadcastVoiceType() { super(null); }
    public float calculateCurrentValue() { return 0; }
    public void setValue(zombie.audio.parameters.ParameterBroadcastVoiceType.BroadcastVoiceType p0) {  }
    public void setCurrentValue(float p0) {  }
    public void startEventInstance(long p0) {  }
    public void stopEventInstance(long p0) {  }
    public enum BroadcastVoiceType {
        Male, Female;
        public int getValue() { return 0; }
    }
}
