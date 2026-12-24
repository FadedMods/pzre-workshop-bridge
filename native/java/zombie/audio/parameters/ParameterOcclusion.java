package zombie.audio.parameters;

import zombie.audio.FMODLocalParameter;

/** Bridge-provided stock occlusion parameter for the PZ:RE fork. */
public final class ParameterOcclusion extends FMODLocalParameter {
    private float currentValue;

    public ParameterOcclusion() {
        super("Occlusion");
    }

    @Override public float calculateCurrentValue() { return currentValue; }
    @Override public void resetToDefault() { currentValue = 0f; }
}
