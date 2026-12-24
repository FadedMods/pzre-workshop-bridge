package zombie.fjlcompat;

/** Never bundled in a production artifact. */
public final class Target {
    public int calls;
    private int renamedCount = 4;
    private static int factor = 10;
    public int value(int argument) { calls++; return argument * 2; }
    public int skip() { calls++; return 5; }
    public int overload() { return 1; }
    public int overload(int argument) { return argument; }
    public int bound(int amount) { return renamedCount + amount; }
}
