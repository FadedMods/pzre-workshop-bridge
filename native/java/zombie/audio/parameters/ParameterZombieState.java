package zombie.audio.parameters;

/** Bridge-provided stock surface for the PZ:RE fork (generated from stock signatures). */
public class ParameterZombieState extends zombie.audio.FMODLocalParameter {
    private final zombie.characters.IsoZombie zombie = null;
    private zombie.audio.parameters.ParameterZombieState.State state;
    public ParameterZombieState(zombie.characters.IsoZombie p0) { super(null); }
    public float calculateCurrentValue() { return 0; }
    public void setState(zombie.audio.parameters.ParameterZombieState.State p0) {  }
    public boolean isState(zombie.audio.parameters.ParameterZombieState.State p0) { return false; }
    public void setCurrentValue(float p0) {  }
    public void startEventInstance(long p0) {  }
    public void stopEventInstance(long p0) {  }
    public enum State {
        Idle, Eating, SearchTarget, LockTarget, AttackScratch, AttackLacerate, AttackBite, Hit, Death, Reanimate, Pushed, GettingUp, Attack, RunOver;
    }
}
