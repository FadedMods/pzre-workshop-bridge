package zombie.audio.parameters;

/** Bridge-provided stock surface for the PZ:RE fork (generated from stock signatures). */
public class ParameterMusicWakeState extends zombie.audio.FMODGlobalParameter {
    private int playerIndex;
    private zombie.audio.parameters.ParameterMusicWakeState.State state;
    public ParameterMusicWakeState() { super(null); }
    public float calculateCurrentValue() { return 0; }
    public void setState(zombie.characters.IsoPlayer p0, zombie.audio.parameters.ParameterMusicWakeState.State p1) {  }
    public void setCurrentValue(float p0) {  }
    public void startEventInstance(long p0) {  }
    public void stopEventInstance(long p0) {  }
    public enum State {
        Awake, Sleeping, WakeNormal, WakeNightmare, WakeZombies;
    }
}
