package zombie.audio;

/** Bridge-provided stock surface for the PZ:RE fork (generated from stock signatures). */
public class LoopedRangedWeaponSounds {
    public static final zombie.audio.LoopedRangedWeaponSounds INSTANCE = null;
    private final java.util.Map<?, ?> soundMap = null;
    private final java.util.Map<?, ?> ownerMap = null;
    static {};
    public LoopedRangedWeaponSounds() { }
    public void startAttackLoopSound(java.lang.Object p0, java.lang.String p1) {  }
    public void stopAttackLoopSound(java.lang.Object p0, boolean p1) {  }
    public boolean isPlaying(java.lang.Object p0) { return false; }
    public boolean isPlaying(java.lang.Object p0, java.lang.String p1) { return false; }
    public void setPosition(java.lang.Object p0, float p1, float p2, float p3) {  }
    public void setParameters(java.lang.Object p0, float p1, float p2) {  }
    public void update() {  }
    public java.lang.Object getOwnerObjectForRemotePlayer(short p0) { return null; }
    public void disconnectPlayer(short p0) {  }
    public static class Parameter {
        final java.lang.String name = null;
        final fmod.fmod.FMOD_STUDIO_PARAMETER_DESCRIPTION parameterDescription = null;
        float value;
        float valueSet;
        public Parameter(java.lang.String p0) { }
        public void update(zombie.audio.BaseSoundEmitter p0, long p1) {  }
    }
    public static class Sound {
        java.lang.Object owner;
        float x;
        float y;
        float z;
        final zombie.audio.LoopedRangedWeaponSounds.Parameter firearmInside = null;
        final zombie.audio.LoopedRangedWeaponSounds.Parameter firearmRoomSize = null;
        final zombie.audio.LoopedRangedWeaponSounds.Parameter localPlayer = null;
        final zombie.audio.LoopedRangedWeaponSounds.Parameter occlusion = null;
        java.lang.String attackLoopSoundName;
        long attackLoopInstance;
        long attackLoopInstancePrev;
        zombie.audio.BaseSoundEmitter emitter;
        public Sound() { }
        public zombie.audio.BaseSoundEmitter getEmitter() { return null; }
        public void setPosition(float p0, float p1, float p2) {  }
        public void setParameters(float p0, float p1) {  }
        public boolean isPlaying() { return false; }
        public boolean isPlaying(java.lang.String p0) { return false; }
        public void startAttackLoopSound(java.lang.String p0) {  }
        public void stopAttackLoopSound(boolean p0) {  }
        public void updateParameters() {  }
        public void resetParameters() {  }
        public void update() {  }
    }
}
