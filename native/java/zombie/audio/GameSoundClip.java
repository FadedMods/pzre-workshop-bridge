package zombie.audio;

/** Bridge-provided stock surface for the PZ:RE fork (generated from stock signatures). */
public class GameSoundClip {
    public static final short INIT_FLAG_DISTANCE_MIN = (short) 0;
    public static final short INIT_FLAG_DISTANCE_MAX = (short) 0;
    public static final short INIT_FLAG_STOP_IMMEDIATE = (short) 0;
    public final zombie.audio.GameSound gameSound = null;
    public java.lang.String event;
    public fmod.fmod.FMOD_STUDIO_EVENT_DESCRIPTION eventDescription;
    public fmod.fmod.FMOD_STUDIO_EVENT_DESCRIPTION eventDescriptionMp;
    public java.lang.String file;
    public float volume;
    public float pitch;
    public float distanceMin;
    public float distanceMax;
    public float reverbMaxRange;
    public float reverbFactor;
    public int priority;
    public short initFlags;
    public short reloadEpoch;
    public GameSoundClip(zombie.audio.GameSound p0) { }
    public java.lang.String getEvent() { return null; }
    public java.lang.String getFile() { return null; }
    public float getVolume() { return 0; }
    public float getPitch() { return 0; }
    public boolean hasMinDistance() { return false; }
    public boolean hasMaxDistance() { return false; }
    public float getMinDistance() { return 0; }
    public float getMaxDistance() { return 0; }
    public boolean isStopImmediate() { return false; }
    public float getEffectiveVolume() { return 0; }
    public float getEffectiveVolumeInMenu() { return 0; }
    public zombie.audio.GameSoundClip checkReloaded() { return null; }
    public fmod.fmod.FMOD_STUDIO_EVENT_DESCRIPTION getEventDescription(boolean p0) { return null; }
    public boolean hasSustainPoints(boolean p0) { return false; }
    public boolean hasParameter(boolean p0, fmod.fmod.FMOD_STUDIO_PARAMETER_DESCRIPTION p1) { return false; }
}
