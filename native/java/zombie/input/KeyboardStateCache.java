package zombie.input;

/** Bridge-provided stock surface for the PZ:RE fork (generated from stock signatures). */
public class KeyboardStateCache {
    private final Object lock = new Object();
    private final KeyboardState state = new KeyboardState();

    public KeyboardStateCache() { }

    public KeyboardState getState() { return state; }
    public KeyboardState getStatePolling() { return state; }

    public void poll() {
        synchronized (lock) {
            state.poll();
        }
    }
}
