package zombie.core.skinnedmodel.animation;

/** Animation player consulted by mounted-rider mixins. */
public class AnimationPlayer {
    public void updateModelTransformsInternal() {}

    public int getSkinningBoneIndex(String bone, int fallback) { return fallback; }
}
