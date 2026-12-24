package zombie.util;

/** Bridge-provided stock pooled-object interface for the PZ:RE fork. */
public interface IPooledObject {
    zombie.util.Pool.PoolReference getPoolReference();
    void setPool(zombie.util.Pool.PoolReference p0);
    void release();
    boolean isFree();
    void setFree(boolean p0);
    default void onReleased() { }
    static <E extends zombie.util.IPooledObject> E[] tryReleaseAndBlank(E[] p0) { return p0; }
    static <E extends zombie.util.IPooledObject> E[] releaseAndBlank(E[] p0) { return p0; }
    static void release(java.util.List<? extends zombie.util.IPooledObject> p0) { }
}
