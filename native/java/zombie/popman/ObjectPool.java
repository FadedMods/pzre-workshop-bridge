package zombie.popman;

/** Bridge-provided stock surface for the PZ:RE fork (generated from stock signatures). */
public class ObjectPool<T> extends zombie.network.statistics.counters.ObjectPoolCounter {
    public ObjectPool() { }
    public ObjectPool(Allocator<T> allocator, String name) { }
    public T alloc() { return null; }
    public void release(T p0) {  }
    public int size() { return 0; }
    public interface Allocator<T> {
        T allocate();
    }
}
