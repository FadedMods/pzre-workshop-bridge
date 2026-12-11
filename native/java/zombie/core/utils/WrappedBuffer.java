package zombie.core.utils;

import java.nio.ByteBuffer;
import java.nio.ByteOrder;

/** Direct pixel storage owned by its caller. */
public final class WrappedBuffer {
    private final int capacity;
    private ByteBuffer buffer;

    public WrappedBuffer(int capacity) {
        this.capacity = capacity;
        buffer = ByteBuffer.allocateDirect(capacity).order(ByteOrder.nativeOrder());
    }

    public ByteBuffer getBuffer() {
        if (isDisposed()) throw new IllegalStateException("Can't get buffer after disposal");
        return buffer;
    }

    public int capacity() { return capacity; }

    public void dispose() {
        if (isDisposed()) throw new IllegalStateException("WrappedBuffer was already disposed");
        buffer = null;
    }

    public boolean isDisposed() { return buffer == null; }
}
