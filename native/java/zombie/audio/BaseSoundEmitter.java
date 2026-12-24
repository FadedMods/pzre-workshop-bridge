package zombie.audio;

/** Bridge-provided stock sound emitter contract for the PZ:RE fork. */
public abstract class BaseSoundEmitter {
    public BaseSoundEmitter() {
    }

    public abstract void randomStart();
    public abstract void setPos(float x, float y, float z);
    public abstract int stopSound(long id);
    public abstract void stopAll();
    public abstract boolean isEmpty();
    public abstract void tick();
}
