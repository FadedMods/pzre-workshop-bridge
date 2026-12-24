package zombie.audio;

/** Bridge-provided stock surface for the PZ:RE fork (generated from stock signatures). */
public class GameSound {
    public java.lang.String name;
    public java.lang.String category;
    public boolean loop;
    public boolean is3d;
    public final java.util.ArrayList<?> clips = null;
    private float userVolume;
    public zombie.audio.GameSound.MasterVolume master;
    public int maxInstancesPerEmitter;
    public short reloadEpoch;
    public GameSound() { }
    public java.lang.String getName() { return null; }
    public java.lang.String getCategory() { return null; }
    public boolean isLooped() { return false; }
    public void setUserVolume(float p0) {  }
    public float getUserVolume() { return 0; }
    public zombie.audio.GameSoundClip getRandomClip() { return null; }
    public float getMaxDistanceOfClips() { return 0; }
    public java.lang.String getMasterName() { return null; }
    public int numClipsUsingParameter(boolean p0, java.lang.String p1) { return 0; }
    public void reset() {  }
    public enum MasterVolume {
        Primary, Ambient, Music, VehicleEngine;
    }
}
