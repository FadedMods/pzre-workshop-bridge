package zombie.core.skinnedmodel.model;

/** Bridge-provided stock surface for the PZ:RE fork (generated from stock signatures). */
public class CharacterMask {
    public CharacterMask() { }
    public void copyFrom(zombie.core.skinnedmodel.model.CharacterMask p0) {  }
    public boolean isAllVisible() { return false; }
    public boolean isBloodBodyPartVisible(zombie.characterTextures.BloodBodyPartType p0) { return false; }
    public boolean isPartVisible(zombie.core.skinnedmodel.model.CharacterMask.Part p0) { return false; }
    public void setAllVisible(boolean p0) {  }
    public void setPartsVisible(java.util.ArrayList p0, boolean p1) {  }
    public enum Part {
        Head, Torso, Pelvis, LeftArm, LeftHand, RightArm, RightHand, LeftLeg, LeftFoot, RightLeg, RightFoot, Dress, Chest, Waist, Belt, Crotch;
        public zombie.core.skinnedmodel.model.CharacterMask.Part fromInt(int p0) { return null; }
        public zombie.characterTextures.BloodBodyPartType[] getBloodBodyPartTypes() { return null; }
        public static zombie.core.skinnedmodel.model.CharacterMask.Part[] leaves() { return values(); }
    }
}
