package examples.zb;

import me.zed_0xff.zombie_buddy.annotations.Patch;
import me.zed_0xff.zombie_buddy.Exposer;

@Exposer.LuaClass(name = "Example.JavaApi")
public final class CommunityMod {
    private static int calls;
    public static int count() { return calls; }
    private static void record() { calls++; }
    @Patch(className = "zombie.fjlcompat.Target", methodName = "value")
    public static class Value {
        @Patch.OnEnter
        public static void enter(@Patch.Argument(value = 0, readOnly = false) int argument) {
            argument += 3;
            record();
        }
        @Patch.OnExit
        public static void exit(@Patch.Return(readOnly = false) int result) { result += 7; }
    }
    @Patch(className = "zombie.fjlcompat.Target", methodName = "skip")
    public static class Skip {
        @Patch.OnEnter(skipOn = true)
        public static boolean enter() { return true; }
        @Patch.OnExit
        public static void exit(@Patch.Return(readOnly = false) int result) { result = 99; }
    }
    @Patch(className = "zombie.fjlcompat.Target", methodName = "overload", strictMatch = true)
    public static class Strict {
        @Patch.OnExit
        public static void exit(@Patch.Return(readOnly = false) int result) { result += 100; }
    }
    @Patch(className = "zombie.fjlcompat.Target", methodName = "bound")
    public static class Bindings {
        @Patch.OnEnter
        public static void enter(@Patch.FieldRW({"oldCount", "renamedCount"}) int count,
                                 int amount, @Patch.NameMap java.util.Map<String, String> names) {
            if (!"renamedCount".equals(names.get("oldCount"))) throw new AssertionError("Alias map missing");
            count += amount;
        }
        @Patch.OnExit
        public static void exit(@Patch.Return(readOnly = false) int result,
                                @Patch.MemberHandle(name = "factor", className = "zombie.fjlcompat.Target", type = int.class)
                                java.lang.invoke.VarHandle factor) {
            result += (int) factor.get();
        }
    }
}
