package pzre.bridge;

import org.lwjglx.input.Keyboard;

/** Polls live SDL2 keyboard and mouse state from the fork into Java input caches. */
public final class NativeInput {
    private static final byte[] KEY_BUFFER = new byte[256];
    private static final int[] MOUSE_BUFFER = new int[6]; // x, y, buttons, wheelDelta, dx, dy
    private static volatile boolean bound;
    private static int mouseX;
    private static int mouseY;
    private static int mouseButtons;
    private static int wheelDelta;
    private static int mouseDeltaX;
    private static int mouseDeltaY;

    private NativeInput() {}

    static void markBound() { bound = true; }

    private static final byte[] PREV_KEYS = new byte[256];

    public static void poll() {
        if (!bound) return;
        if (pollNative(KEY_BUFFER, MOUSE_BUFFER)) {
            for (int k : new int[] { Keyboard.KEY_O, Keyboard.KEY_DELETE, Keyboard.KEY_APOSTROPHE }) {
                if (KEY_BUFFER[k] != 0 && PREV_KEYS[k] == 0) {
                    System.out.println("[PZ:RE] NativeInput key down: " + Keyboard.getKeyName(k)
                            + " (shift=" + (KEY_BUFFER[Keyboard.KEY_LSHIFT] != 0) + ")");
                }
            }
            System.arraycopy(KEY_BUFFER, 0, PREV_KEYS, 0, 256);
            Keyboard.updateNativeState(KEY_BUFFER);
            mouseX = MOUSE_BUFFER[0];
            mouseY = MOUSE_BUFFER[1];
            mouseButtons = MOUSE_BUFFER[2];
            wheelDelta = MOUSE_BUFFER[3];
            mouseDeltaX = MOUSE_BUFFER[4];
            mouseDeltaY = MOUSE_BUFFER[5];
        }
    }

    public static void setMouseCapture(boolean capture) {
        if (bound) setMouseCaptureNative(capture);
    }

    public static void syncHiddenGlfwWindow(long hiddenHwnd, boolean uiOpen) {
        if (bound && hiddenHwnd != 0) {
            syncHiddenGlfwWindowNative(hiddenHwnd, uiOpen, mouseButtons, mouseX, mouseY);
        }
    }

    public static int mouseX() { return mouseX; }
    public static int mouseY() { return mouseY; }
    public static int mouseDeltaX() { return mouseDeltaX; }
    public static int mouseDeltaY() { return mouseDeltaY; }
    public static int mouseButtons() { return mouseButtons; }
    public static int wheelDelta() { return wheelDelta; }
    public static boolean mouseButtonDown(int button) {
        return button >= 0 && button < 8 && (mouseButtons & (1 << button)) != 0;
    }

    private static native boolean pollNative(byte[] keys, int[] mouse);
    private static native void setMouseCaptureNative(boolean capture);
    private static native void syncHiddenGlfwWindowNative(long hiddenHwnd, boolean uiOpen, int buttons, int mx, int my);
}
