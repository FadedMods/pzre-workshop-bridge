package zombie.audio;

/** Bridge-provided stock surface for the PZ:RE fork (generated from stock signatures). */
public abstract class FMODParameter {
    private final java.lang.String name = null;
    private final fmod.fmod.FMOD_STUDIO_PARAMETER_DESCRIPTION parameterDescription = null;
    private float currentValue;
    public FMODParameter(java.lang.String p0) { }
    public java.lang.String getName() { return null; }
    public fmod.fmod.FMOD_STUDIO_PARAMETER_DESCRIPTION getParameterDescription() { return null; }
    public fmod.fmod.FMOD_STUDIO_PARAMETER_ID getParameterID() { return null; }
    public float getCurrentValue() { return 0; }
    public void update() {  }
    public void resetToDefault() {  }
    public abstract float calculateCurrentValue();
    public abstract void setCurrentValue(float p0);
    public abstract void startEventInstance(long p0);
    public abstract void stopEventInstance(long p0);
}
