package zombie.input;

/** Bridge-provided stock surface for the PZ:RE fork (generated from stock signatures). */
public class ControllerStateCache {
    private final Object lock = new Object();
    public ControllerStateCache() { }
    public org.lwjglx.input.Controller getController(int p0) { return null; }
    private final ControllerState state = new ControllerState();
    public ControllerState getState() { return state; }
    public ControllerState getStatePolling() { return state; }

    public void poll() {  }
}
