package zombie.util;

/** Bridge-provided stock surface for the PZ:RE fork (generated from stock signatures). */
public abstract class PooledObject implements zombie.util.IPooledObject {
    private boolean isFree;
    private zombie.util.Pool.PoolReference pool;
    public PooledObject() { }
    public zombie.util.Pool.PoolReference getPoolReference() { return null; }
    public void setPool(zombie.util.Pool.PoolReference p0) {  }
    public void release() {  }
    public boolean isFree() { return false; }
    public void setFree(boolean p0) {  }
}
