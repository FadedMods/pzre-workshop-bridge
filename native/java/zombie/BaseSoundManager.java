package zombie;

public abstract class BaseSoundManager {
    public abstract long playUISound(String name);
    public abstract boolean isPlayingUISound(String name);
    public abstract boolean isPlayingUISound(long handle);
    public abstract void stopUISound(long handle);
}
