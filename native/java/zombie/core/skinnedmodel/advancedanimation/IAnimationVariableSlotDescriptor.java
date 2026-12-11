package zombie.core.skinnedmodel.advancedanimation;

@FunctionalInterface
public interface IAnimationVariableSlotDescriptor {
    IAnimationVariableSlotDescriptor Null = source -> "";
    String getDescription(IAnimationVariableSource source);
}
