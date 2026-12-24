package examples.zb;

import me.zed_0xff.zombie_buddy.annotations.Patch;
import zombie.fjlcompat.Target;

@Patch(className = "zombie.fjlcompat.Target", methodName = "value", isAdvice = false)
public final class StaticDelegation {
    public static boolean enabled = true;

    public static int value(@Patch.This Target receiver, int argument) {
        receiver.calls += 10;
        return enabled ? argument + 100 : argument;
    }
}
