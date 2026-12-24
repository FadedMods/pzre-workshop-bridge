package zombie.core.skinnedmodel.animation;

/** Track identity used by the stock animation callback signature. */
public class AnimationTrack {
    public BoneAxis deferredBoneAxis;
    public boolean isPlaying;
    public int priority;
    public float currentTimeValue;
    public float speedDelta;
    public float blendWeight;
    public float blendFieldWeight;
    public String name;
    public zombie.util.list.IntMap poseAdjustments;

    public org.lwjgl.util.vector.Vector3f initialAdjustment;
    public boolean reverse;
    public void Update(float p0) {  }
    public static zombie.core.skinnedmodel.animation.AnimationTrack alloc() { return null; }
    public static zombie.core.skinnedmodel.animation.AnimationTrack createClone(zombie.core.skinnedmodel.animation.AnimationTrack p0, java.util.function.Supplier p1) { return null; }
    public void get(int p0, org.lwjgl.util.vector.Vector3f p1, org.lwjgl.util.vector.Quaternion p2, org.lwjgl.util.vector.Vector3f p3) {  }
    public float getBlendFieldWeight() { return 0; }
    public float getBlendWeight() { return 0; }
    public float getBoneWeight(int p0) { return 0; }
    public zombie.core.skinnedmodel.animation.AnimationClip getClip() { return null; }
    public float getCurrentAnimationTime() { return 0; }
    public org.lwjgl.util.vector.Vector3f getCurrentDeferredCounterPosition(org.lwjgl.util.vector.Vector3f p0) { return null; }
    public float getCurrentTimeValue() { return 0; }
    public int getDeferredMovementBoneIdx() { return 0; }
    public float getDuration() { return 0; }
    public int getLayerIdx() { return 0; }
    public int getPriority() { return 0; }
    public float getSpeedDelta() { return 0; }
    public boolean getUseDeferredRotation() { return false; }
    public boolean hasBoneMask() { return false; }
    public boolean hasClip() { return false; }
    public void initRagdollTransforms(zombie.core.skinnedmodel.animation.TwistableBoneTransform[] p0) {  }
    public boolean isFinished() { return false; }
    public boolean isGrappler() { return false; }
    public boolean isLooping() { return false; }
    public boolean isRagdoll() { return false; }
    public void setBlendWeight(float p0) {  }
    public void setCurrentTimeValue(float p0) {  }
    public void setSpeedDelta(float p0) {  }
}
