package zombie.core.input;

/** Bridge-provided stock surface for the PZ:RE fork (generated from stock signatures). */
public class Input {
    public boolean[][] controllerPressed = new boolean[4][32];
    public boolean[][] controllerWasPressed = new boolean[4][32];
    public Input() { }
    public int getAxisCount(int p0) { return 0; }
    public float getAxisValue(int p0, int p1) { return 0; }
    public org.lwjglx.input.Controller getController(int p0) { return null; }
    public int getControllerCount() { return 0; }
    public void updateGameThread() {  }
}
