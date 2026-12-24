package zombie.input;

import pzre.bridge.NativeInput;

/** Bridge-provided stock surface for the PZ:RE fork (generated from stock signatures). */
public class Mouse {
    private static MouseStateCache s_mouseStateCache = new MouseStateCache();
    public static boolean[] buttonDownStates = new boolean[8];
    public static boolean[] buttonPrevStates = new boolean[8];
    public static boolean[] uiCaptured = new boolean[8];
    protected static int x;
    protected static int y;
    public static int wheelDelta;

    public Mouse() { }

    public static int getWheelState() { return wheelDelta; }
    public static int getXA() { return x; }
    public static int getYA() { return y; }
    public static int getX() { return x; }
    public static int getY() { return y; }

    public static boolean isButtonDown(int button) {
        return button >= 0 && button < buttonDownStates.length && buttonDownStates[button];
    }

    public static boolean isButtonDownUICheck(int button) {
        return button >= 0 && button < buttonDownStates.length && buttonDownStates[button] && !uiCaptured[button];
    }

    public static void update() {
        System.arraycopy(buttonDownStates, 0, buttonPrevStates, 0, buttonDownStates.length);
        x = NativeInput.mouseX();
        y = NativeInput.mouseY();
        wheelDelta = NativeInput.wheelDelta();
        for (int i = 0; i < buttonDownStates.length; i++) {
            buttonDownStates[i] = NativeInput.mouseButtonDown(i);
        }
    }

    public static boolean isRightDelay() { return false; }
    public static void renderCursorTexture() { }
}
