package zombie;

public final class SoundManager extends BaseSoundManager {
    public static BaseSoundManager instance = new SoundManager();

    // Stock state the game's sound takeover rewires to its own FMOD buses.
    private boolean initialized;
    private long inGameGroupBus;
    private long musicGroupBus;

    @Override
    public long playUISound(String name) { return playNative(name); }

    @Override
    public boolean isPlayingUISound(String name) { return playingNameNative(name); }

    @Override
    public boolean isPlayingUISound(long handle) { return playingHandleNative(handle); }

    @Override
    public void stopUISound(long handle) { stopNative(handle); }

    public void setUiSoundMuted(boolean muted) { muteNative(muted); }
    public boolean isUiSoundMuted() { return mutedNative(); }

    private static native long playNative(String name);
    private static native boolean playingNameNative(String name);
    private static native boolean playingHandleNative(long handle);
    private static native void stopNative(long handle);
    private static native void muteNative(boolean muted);
    private static native boolean mutedNative();

    public void Update() {  }
}
