package zombie.core.skinnedmodel.advancedanimation;

import java.util.function.Consumer;
import java.util.function.Supplier;

public final class AnimationVariableSlotCallbackBool {
    private AnimationVariableSlotCallbackBool() {}

    @FunctionalInterface
    public interface CallbackGetStrongTyped extends Supplier<Boolean> {}

    @FunctionalInterface
    public interface CallbackSetStrongTyped extends Consumer<Boolean> {}
}
