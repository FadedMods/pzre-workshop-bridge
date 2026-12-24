package zombie.input;

import org.lwjglx.input.Keyboard;

/** Bridge-provided stock surface for the PZ:RE fork (generated from stock signatures). */
public class GameKeyboard {
    private static boolean[] lastDown = new boolean[512];
    private static boolean[] down = new boolean[512];
    private static boolean[] last = new boolean[512];
    private static boolean[] eaten = new boolean[512];
    public static boolean doLuaKeyPressed = true;

    public GameKeyboard() { }

    public static void eatKeyPress(int key) {
        if (key >= 0 && key < eaten.length) {
            eaten[key] = true;
        }
    }

    public static boolean isKeyDown(int key) {
        return key >= 0 && key < down.length && down[key];
    }

    public static boolean isKeyPressed(int key) {
        return key >= 0 && key < down.length && down[key] && !lastDown[key] && !eaten[key];
    }

    public static void update() {
        System.arraycopy(down, 0, lastDown, 0, down.length);
        System.arraycopy(down, 0, last, 0, down.length);
        for (int i = 0; i < 256; i++) {
            boolean cur = Keyboard.isKeyDown(i);
            down[i] = cur;
            if (!cur) eaten[i] = false;
        }
    }
}
