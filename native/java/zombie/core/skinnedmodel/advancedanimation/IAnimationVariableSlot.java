package zombie.core.skinnedmodel.advancedanimation;

public interface IAnimationVariableSlot {
    String getKey();
    String getValueString();
    float getValueFloat();
    int getValueInt();
    boolean getValueBool();
    void setValue(String value);
    void setValue(float value);
    void setValue(int value);
    void setValue(boolean value);
    AnimationVariableType getType();
    boolean canConvertFrom(String value);
    void clear();

    default <E extends Enum<E>> E getEnumValue(E fallback) {
        String value = getValueString();
        if (fallback == null || value.isEmpty()) return fallback;
        for (E candidate : fallback.getDeclaringClass().getEnumConstants()) {
            if (candidate.name().equalsIgnoreCase(value)) return candidate;
        }
        return fallback;
    }
    default <E extends Enum<E>> void setEnumValue(E value) {
        if (value == null) clear();
        else setValue(value.name());
    }
    default boolean isReadOnly() { return false; }
    default boolean setReadOnly(boolean value) { return false; }
    default AnimationVariableHandle getHandle() { return AnimationVariableHandle.alloc(getKey()); }
    default String getDescription(IAnimationVariableSource source) { return ""; }
}
