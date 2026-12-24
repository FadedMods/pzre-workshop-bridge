package zombie.input;

/** Bridge-provided stock surface for the PZ:RE fork (generated from stock signatures). */
public class MouseStateCache {
    private final Object lock = new Object();
    private final MouseState state = new MouseState();

    public MouseStateCache() { }

    public MouseState getState() { return state; }
    public MouseState getStatePolling() { return state; }

    public void poll() {
        synchronized (lock) {
            state.poll();
        }
    }
}
