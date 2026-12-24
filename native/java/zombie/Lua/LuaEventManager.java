package zombie.Lua;

import java.util.HashMap;
import java.util.Map;
import se.krka.kahlua.vm.KahluaTable;

/** Stock Java event calls share the fork bridge's Lua event registry. */
public final class LuaEventManager {
    private static final Map<String, Event> events = new HashMap<>();

    private LuaEventManager() {}

    static void resetBridgeEvents() {
        events.clear();
    }

    public static Event AddEvent(String name) {
        if (name == null || name.isEmpty() || name.indexOf('\0') >= 0)
            throw new IllegalArgumentException("Expected a Lua event name");
        Event previous = events.get(name);
        if (previous != null) return previous;
        if (LuaManager.env == null || !(LuaManager.env.rawget("LuaEventManager") instanceof KahluaTable manager))
            throw new IllegalStateException("The native Lua event manager is unavailable");
        var result = LuaManager.caller.protectedCall(LuaManager.thread, manager.rawget("AddEvent"), name);
        if (!result.isSuccess())
            throw new IllegalStateException(result.getErrorString());
        var event = new Event(name);
        events.put(name, event);
        return event;
    }

    public static void triggerEvent(String event) { dispatch(event); }
    public static void triggerEvent(String event, Object a) { dispatch(event, a); }
    public static void triggerEvent(String event, Object a, Object b) { dispatch(event, a, b); }
    public static void triggerEvent(String event, Object a, Object b, Object c) { dispatch(event, a, b, c); }
    public static void triggerEvent(String event, Object a, Object b, Object c, Object d) { dispatch(event, a, b, c, d); }
    public static void triggerEvent(String event, Object a, Object b, Object c, Object d, Object e) {
        dispatch(event, a, b, c, d, e);
    }

    private static void dispatch(String event, Object... values) {
        var globals = LuaManager.env;
        var caller = LuaManager.caller;
        var thread = LuaManager.thread;
        if (globals == null || caller == null || thread == null) return;
        var trigger = globals.rawget("triggerEvent");
        if (trigger == null) return;
        var arguments = new Object[values.length + 1];
        arguments[0] = event;
        System.arraycopy(values, 0, arguments, 1, values.length);
        caller.protectedCall(thread, trigger, arguments);
    }

    public static void RunQueuedEvents() {  }

    public static void triggerEvent(java.lang.String p0, java.lang.Object p1, java.lang.Object p2, java.lang.Object p3, java.lang.Object p4, java.lang.Object p5, java.lang.Object p6) {  }
}
