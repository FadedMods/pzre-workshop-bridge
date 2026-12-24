package zombie.Lua;

/** The Java identity of an event registered in the native Lua interpreter. */
public final class Event {
    public final String name;

    Event(String name) {
        this.name = name;
    }

    public boolean trigger(se.krka.kahlua.vm.KahluaTable p0, se.krka.kahlua.integration.LuaCaller p1, java.lang.Object[] p2) { return false; }
}
