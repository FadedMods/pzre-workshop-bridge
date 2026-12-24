package zombie;

public abstract class BaseSoundManager {
    public abstract long playUISound(String name);
    public abstract boolean isPlayingUISound(String name);
    public abstract boolean isPlayingUISound(long handle);
    public abstract void stopUISound(long handle);

    // Stock group volumes; the fork mixes natively, these mirror the values.
    private float soundVolume = 0.8f;
    private float ambientVolume = 0.8f;
    private float musicVolume = 0.8f;
    private float vehicleEngineVolume = 0.8f;

    public void setSoundVolume(float volume) { soundVolume = volume; }
    public float getSoundVolume() { return soundVolume; }
    public void setAmbientVolume(float volume) { ambientVolume = volume; }
    public float getAmbientVolume() { return ambientVolume; }
    public void setMusicVolume(float volume) { musicVolume = volume; }
    public float getMusicVolume() { return musicVolume; }
    public void setVehicleEngineVolume(float volume) { vehicleEngineVolume = volume; }
    public float getVehicleEngineVolume() { return vehicleEngineVolume; }
}
