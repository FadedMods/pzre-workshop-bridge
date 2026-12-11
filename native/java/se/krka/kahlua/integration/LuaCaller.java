package se.krka.kahlua.integration;

import se.krka.kahlua.vm.KahluaThread;

public final class LuaCaller {
    public LuaReturn protectedCall(KahluaThread thread, Object function, Object... arguments) {
        return new LuaReturn(pcall(thread, function, arguments));
    }

    public Object[] pcall(KahluaThread thread, Object function, Object... arguments) {
        return thread.pcall(function, arguments);
    }
}
