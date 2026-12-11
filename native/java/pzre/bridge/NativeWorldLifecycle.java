package pzre.bridge;

public final class NativeWorldLifecycle {
    public static final int INIT = 1;
    public static final int UPDATE = 2;
    public static final int CLOSE = 4;
    static final int RENDER = 8;
    static final int ZOMBIE_UPDATE = 16;
    static final int CHARACTER_PREUPDATE = 32;
    private static int actorCallbacks;

    private NativeWorldLifecycle() {}

    static native boolean enable(int phases);
    public static native boolean forward(int phase);
    static void enableActorCallbacks(int phases) { actorCallbacks = phases; }
    static boolean hasActorCallback(int phase) { return (actorCallbacks & phase) != 0; }
}
