package zombie.audio.parameters;

/** Bridge-provided stock surface for the PZ:RE fork (generated from stock signatures). */
public class ParameterMusicState extends zombie.audio.FMODGlobalParameter {
    private zombie.audio.parameters.ParameterMusicState.State state;
    public ParameterMusicState() { super(null); }
    public float calculateCurrentValue() { return 0; }
    public void setState(zombie.audio.parameters.ParameterMusicState.State p0) {  }
    public void setCurrentValue(float p0) {  }
    public void startEventInstance(long p0) {  }
    public void stopEventInstance(long p0) {  }
    public enum State {
        MainMenu, Loading, InGame, PauseMenu, Tutorial;
    }
}
