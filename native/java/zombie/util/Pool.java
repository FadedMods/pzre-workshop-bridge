package zombie.util;

import java.util.function.Supplier;

/** Bridge-provided stock surface for the PZ:RE fork (generated from stock signatures). */
public final class Pool<PO extends IPooledObject> {
    public static final int DEFAULT_MAX_FREE = 32;
    private final Supplier<PO> allocator;

    public Pool(Supplier<PO> allocator) {
        this.allocator = allocator;
    }

    public PO alloc() {
        return allocator == null ? null : allocator.get();
    }

    public void release(IPooledObject item) {
        if (item != null) item.release();
    }

    public static <E> E tryRelease(E item) {
        if (item instanceof IPooledObject pooled) pooled.release();
        return item;
    }

    public int getID() { return 0; }

    public static class PoolReference {
        public PoolReference() { }
    }

    public static class PoolStacks {
        public PoolStacks() { }
    }
}
