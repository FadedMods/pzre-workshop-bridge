package examples.zb;

import me.zed_0xff.zombie_buddy.annotations.Patch;
import net.bytebuddy.asm.Advice;

/** Real advice execution fixture for the direct @Advice.Enter binding used by Staircast. */
@Patch(className = "zombie.fjlcompat.Target", methodName = "value")
public final class DirectAdviceBindings {
    @Patch.OnEnter
    public static boolean enter(@Advice.Argument(0) int value) { return value > 0; }

    @Patch.OnExit
    public static void exit(@Advice.Enter boolean entered, int value,
                            @Advice.Return(readOnly = false) int result) {
        if (entered) result += value + 10;
    }
}
