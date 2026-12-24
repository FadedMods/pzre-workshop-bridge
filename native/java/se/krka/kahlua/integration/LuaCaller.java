package se.krka.kahlua.integration;

import se.krka.kahlua.vm.KahluaThread;

public final class LuaCaller {
    public LuaReturn protectedCall(KahluaThread thread, Object function, Object... arguments) {
        return new LuaReturn(pcall(thread, function, arguments));
    }

    public Object[] pcall(KahluaThread thread, Object function, Object... arguments) {
        return thread.pcall(function, arguments);
    }

    public void protectedCallVoid(se.krka.kahlua.vm.KahluaThread p0, java.lang.Object p1, java.lang.Object p2) {  }
    public void protectedCallVoid(se.krka.kahlua.vm.KahluaThread p0, java.lang.Object p1, java.lang.Object p2, java.lang.Object p3) {  }
    public void protectedCallVoid(se.krka.kahlua.vm.KahluaThread p0, java.lang.Object p1, java.lang.Object p2, java.lang.Object p3, java.lang.Object p4) {  }
    public void protectedCallVoid(se.krka.kahlua.vm.KahluaThread p0, java.lang.Object p1, java.lang.Object[] p2) {  }

    public void pcallvoid(se.krka.kahlua.vm.KahluaThread p0, java.lang.Object p1, java.lang.Object[] p2) {  }
}
