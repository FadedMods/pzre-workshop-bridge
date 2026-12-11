package zombie.core.skinnedmodel.advancedanimation;

public interface IAnimationVariableSource {
    IAnimationVariableSlot getVariable(AnimationVariableHandle handle);
    Iterable<IAnimationVariableSlot> getGameVariables();

    default IAnimationVariableSlot getVariable(String name) { return getVariable(AnimationVariableHandle.alloc(name)); }
    default String getVariableString(String name) {
        var variable = getVariable(name);
        return variable == null ? "" : variable.getValueString();
    }
    default float getVariableFloat(String name, float fallback) {
        var variable = getVariable(name);
        return variable == null ? fallback : variable.getValueFloat();
    }
    default boolean getVariableBoolean(String name) { return getVariableBoolean(name, false); }
    default boolean getVariableBoolean(String name, boolean fallback) {
        var variable = getVariable(name);
        return variable == null ? fallback : variable.getValueBool();
    }
    default boolean getVariableBoolean(AnimationVariableHandle handle) {
        var variable = getVariable(handle);
        return variable != null && variable.getValueBool();
    }
    default <E extends Enum<E>> E getVariableEnum(String name, E fallback) {
        var variable = getVariable(name);
        return variable == null ? fallback : variable.getEnumValue(fallback);
    }
    default boolean isVariable(String name, String value) { return getVariableString(name).equalsIgnoreCase(value); }
    default boolean containsVariable(String name) { return getVariable(name) != null; }
    default IAnimationVariableSource getSubVariableSource(String name) { return null; }
}
