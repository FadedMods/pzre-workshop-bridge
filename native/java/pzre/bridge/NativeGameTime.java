package pzre.bridge;

/** Reads the fork's current speed-control state. */
public final class NativeGameTime {
    private NativeGameTime() {}

    public static native boolean isPaused();
    public static native float multiplier();
}
