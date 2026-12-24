package zombie.input;

import pzre.bridge.NativeInput;

/** Bridge-provided stock surface for the PZ:RE fork (generated from stock signatures). */
public class MouseState {
    private int wheelDelta;
    private int mouseX;
    private int mouseY;
    private boolean[] buttonDownStates = new boolean[8];
    private boolean[] buttonPrevStates = new boolean[8];
    private boolean polled;

    public MouseState() { }

    public void poll() {
        System.arraycopy(buttonDownStates, 0, buttonPrevStates, 0, buttonDownStates.length);
        mouseX = NativeInput.mouseX();
        mouseY = NativeInput.mouseY();
        wheelDelta = NativeInput.wheelDelta();
        for (int i = 0; i < buttonDownStates.length; i++) {
            buttonDownStates[i] = NativeInput.mouseButtonDown(i);
        }
        polled = true;
    }

    public int getX() { return mouseX; }
    public int getY() { return mouseY; }
    public boolean isButtonDown(int b) { return b >= 0 && b < buttonDownStates.length && buttonDownStates[b]; }
    public int getDWheel() { return wheelDelta; }
    public void resetDWheel() { wheelDelta = 0; }
    public boolean wasPolled() { return polled; }
}
