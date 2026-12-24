package zombie.Lua;

public final class LuaEventManager {
    public static final java.util.List<String> events = new java.util.ArrayList<>();
    public static String event;
    public static Object argument;
    public static void triggerEvent(String name, Object value) { events.add(name); event = name; argument = value; }
}
