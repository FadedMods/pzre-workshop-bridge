package zombie.Lua;

/** The Java identity of an event registered in the native Lua interpreter. */
public final class Event {
    public final String name;

    Event(String name) {
        this.name = name;
    }
}
