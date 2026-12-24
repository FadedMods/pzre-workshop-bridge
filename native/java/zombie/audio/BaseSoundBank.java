package zombie.audio;

/** Bridge-provided stock surface for the PZ:RE fork (generated from stock signatures). */
public abstract class BaseSoundBank {
    public static zombie.audio.BaseSoundBank instance;
    public BaseSoundBank() { }
    public abstract void addVoice(java.lang.String p0, java.lang.String p1, float p2);
    public abstract void addFootstep(java.lang.String p0, java.lang.String p1, java.lang.String p2, java.lang.String p3, java.lang.String p4);
    public abstract fmod.fmod.FMODVoice getVoice(java.lang.String p0);
    public abstract fmod.fmod.FMODFootstep getFootstep(java.lang.String p0);
}
