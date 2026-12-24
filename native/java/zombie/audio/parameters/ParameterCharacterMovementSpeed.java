package zombie.audio.parameters;

/** Bridge-provided stock surface for the PZ:RE fork (generated from stock signatures). */
public class ParameterCharacterMovementSpeed extends zombie.audio.FMODLocalParameter {
    private final zombie.characters.IsoGameCharacter character = null;
    private zombie.audio.parameters.ParameterCharacterMovementSpeed.MovementType movementType;
    public ParameterCharacterMovementSpeed(zombie.characters.IsoGameCharacter p0) { super(null); }
    public float calculateCurrentValue() { return 0; }
    public void setMovementType(zombie.audio.parameters.ParameterCharacterMovementSpeed.MovementType p0) {  }
    public void setCurrentValue(float p0) {  }
    public void startEventInstance(long p0) {  }
    public void stopEventInstance(long p0) {  }
    public enum MovementType {
        SneakWalk, SneakRun, Strafe, Walk, Run, Sprint;
    }
}
