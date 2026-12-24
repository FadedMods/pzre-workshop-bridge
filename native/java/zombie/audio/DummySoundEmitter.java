package zombie.audio;

/** Bridge-provided stock surface for the PZ:RE fork (generated from stock signatures). */
public class DummySoundEmitter extends zombie.audio.BaseSoundEmitter {
    public DummySoundEmitter() { }
    public void randomStart() {  }
    public void setPos(float p0, float p1, float p2) {  }
    public int stopSound(long p0) { return 0; }
    public int stopSoundDelayRelease(long p0) { return 0; }
    public void stopSoundLocal(long p0) {  }
    public void stopOrTriggerSoundLocal(long p0) {  }
    public int stopSoundByName(java.lang.String p0) { return 0; }
    public void stopOrTriggerSound(long p0) {  }
    public void stopOrTriggerSoundByName(java.lang.String p0) {  }
    public void setVolume(long p0, float p1) {  }
    public void setPitch(long p0, float p1) {  }
    public boolean hasSustainPoints(long p0) { return false; }
    public void setParameterValue(long p0, fmod.fmod.FMOD_STUDIO_PARAMETER_DESCRIPTION p1, float p2) {  }
    public void setParameterValueByName(long p0, java.lang.String p1, float p2) {  }
    public boolean isUsingParameter(long p0, java.lang.String p1) { return false; }
    public void setTimelinePosition(long p0, java.lang.String p1) {  }
    public void triggerCue(long p0) {  }
    public void set3D(long p0, boolean p1) {  }
    public void setVolumeAll(float p0) {  }
    public void stopAll() {  }
    public long playSound(java.lang.String p0) { return 0; }
    public long playSound(java.lang.String p0, zombie.characters.IsoGameCharacter p1) { return 0; }
    public long playSound(java.lang.String p0, int p1, int p2, int p3) { return 0; }
    public long playSound(java.lang.String p0, zombie.iso.IsoGridSquare p1) { return 0; }
    public long playSound(java.lang.String p0, boolean p1) { return 0; }
    public long playSound(java.lang.String p0, zombie.iso.IsoObject p1) { return 0; }
    public long playSoundImpl(java.lang.String p0, zombie.iso.IsoGridSquare p1) { return 0; }
    public long playSoundImpl(java.lang.String p0, boolean p1, zombie.iso.IsoObject p2) { return 0; }
    public long playSoundImpl(java.lang.String p0, zombie.iso.IsoObject p1) { return 0; }
    public long playClip(zombie.audio.GameSoundClip p0, zombie.iso.IsoObject p1) { return 0; }
    public long playAmbientSound(java.lang.String p0) { return 0; }
    public void tick() {  }
    public void updatePositionsOnly() {  }
    public boolean hasSoundsToStart() { return false; }
    public boolean isEmpty() { return false; }
    public boolean isPlaying(long p0) { return false; }
    public boolean isPlaying(java.lang.String p0) { return false; }
    public boolean restart(long p0) { return false; }
    public void setPlayRemoteEvents(boolean p0) {  }
    public long playSoundLooped(java.lang.String p0) { return 0; }
    public long playSoundLoopedImpl(java.lang.String p0) { return 0; }
    public long playAmbientLoopedImpl(java.lang.String p0) { return 0; }
}
