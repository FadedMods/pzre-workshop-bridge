package pzre.bridge;

public final class NativeViewport {
    private NativeViewport() {}

    public static int left(int player) { return metric(player, 0); }
    public static int top(int player) { return metric(player, 1); }
    public static int width() { return metric(0, 2); }
    public static int height() { return metric(0, 3); }

    private static native int metric(int player, int axis);
}
