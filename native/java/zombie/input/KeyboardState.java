package zombie.input;

import org.lwjglx.input.Keyboard;

/** Bridge-provided stock surface for the PZ:RE fork (generated from stock signatures). */
public class KeyboardState {
    private boolean[] keyDownStates = new boolean[512];
    private boolean polled;

    public KeyboardState() { }

    public void poll() {
        for (int i = 0; i < 256; i++) {
            keyDownStates[i] = Keyboard.isKeyDown(i);
        }
        polled = true;
    }

    public boolean wasPolled() { return polled; }

    public boolean isKeyDown(int key) {
        if (key < 0 || key >= keyDownStates.length) return false;
        return polled ? keyDownStates[key] : Keyboard.isKeyDown(key);
    }
}
