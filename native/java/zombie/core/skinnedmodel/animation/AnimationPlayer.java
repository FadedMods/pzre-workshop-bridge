package zombie.core.skinnedmodel.animation;

import java.util.HashMap;
import java.util.Map;
import org.lwjgl.util.vector.Matrix4f;
import org.lwjgl.util.vector.Vector3f;
import zombie.characters.IsoGameCharacter;

/** Parent-first local pose supplied by a Java animation client. Angles are radians. */
public class AnimationPlayer {
    public zombie.core.skinnedmodel.animation.sharedskele.SharedSkeleAnimationRepository sharedSkeleAnimationRepo;
    public java.util.ArrayList reparentedBoneBindings = new java.util.ArrayList();
    public float boneTransformsTimeDelta;
    public zombie.core.skinnedmodel.animation.LiveAnimationTrackEntries liveAnimationTrackEntries;

    private final Map<String,Integer> indices = new HashMap<>();
    private int[] parents = {}, effectiveParents = {}, twist = {};
    private Matrix4f[] local = {}, posed = {}, modelTransforms = {}, inverseBind = {}, skin = {};
    private final Vector3f up = new Vector3f(0, 1, 0);
    private float angle, targetAngle, twistAngle, maxTwistAngle = (float)Math.PI / 2;
    private IsoGameCharacter actor;
    public AnimationPlayer parentPlayer;

    private static Matrix4f[] matrices(int size) {
        var result = new Matrix4f[size];
        for (int i = 0; i < size; i++) result[i] = new Matrix4f();
        return result;
    }

    public void bindSkeleton(String[] names, int[] hierarchy, Matrix4f[] offsets) {
        int n = names.length;
        if (hierarchy.length != n || offsets.length != n) throw new IllegalArgumentException("Bone count");
        var keys = new HashMap<String,Integer>();
        var bind = matrices(n);
        for (int i = 0; i < n; i++) {
            if (hierarchy[i] < -1 || hierarchy[i] >= i || names[i] == null || names[i].isEmpty()
                    || keys.put(names[i], i) != null) throw new IllegalArgumentException("Invalid bone " + i);
            bind[i].load(offsets[i]);
        }
        indices.clear();
        indices.putAll(keys);
        parents = hierarchy.clone();
        effectiveParents = hierarchy.clone();
        inverseBind = bind;
        local = matrices(n);
        posed = matrices(n);
        skin = matrices(n);
        modelTransforms = matrices(n);
        twist = new int[0];
    }

    public int getSkinningBoneIndex(String bone, int fallback) { return indices.getOrDefault(bone, fallback); }
    public int getModelTransformsCount() { return local.length; }
    public Matrix4f getModelTransformAt(int index) { return modelTransforms[index]; }
    public Matrix4f getBoneModelTransform(int index, Matrix4f result) { return result.load(modelTransforms[index]); }
    public Matrix4f skinMatrix(int index) { return skin[index]; }
    public void setLocalPose(int index, Matrix4f value) { local[index].load(value); }
    public IsoGameCharacter getIsoGameCharacter() { return actor; }
    public void setIsoGameCharacter(IsoGameCharacter value) { actor = value; }
    public float getAngle() { return angle; }
    public void setAngle(float value) { angle = value; }
    public float getTargetAngle() { return targetAngle; }
    public void setTargetAngle(float value) { targetAngle = value; }
    public float getMaxTwistAngle() { return maxTwistAngle; }
    public void setMaxTwistAngle(float value) { maxTwistAngle = Math.max(0, value); }
    public float getTwistAngle() { return twistAngle; }
    public float getTargetTwistAngle() {
        double delta = (double)targetAngle - angle;
        float yaw = (float)Math.atan2(Math.sin(delta), Math.cos(delta));
        return Math.max(-maxTwistAngle, Math.min(maxTwistAngle, yaw));
    }
    public void setTwistBones(String... names) {
        twist = java.util.Arrays.stream(names).mapToInt(name -> getSkinningBoneIndex(name, -1))
                .filter(i -> i >= 0).distinct().toArray();
    }
    public int getNumTwistBones() { return twist.length; }
    public void addBoneReparent(String child, String parent) {
        int c = getSkinningBoneIndex(child, -1), p = getSkinningBoneIndex(parent, -1);
        if (p < 0 || p >= c) throw new IllegalArgumentException("Expected an earlier parent bone");
        parents[c] = p;
    }

    private void updateTwistBone() {
        twistAngle = getTargetTwistAngle();
        for (int i = 0; i < local.length; i++) posed[i].load(local[i]);
        for (int i : twist) posed[i].rotate(twistAngle / twist.length, up);
    }
    private void applyBoneReParenting() {
        System.arraycopy(parents, 0, effectiveParents, 0, parents.length);
    }
    private void updateModelTransforms() { updateModelTransformsInternal(); }
    public void updateModelTransformsInternal() {
        for (int i = 0; i < posed.length; i++) {
            int p = effectiveParents[i];
            if (p < 0) modelTransforms[i].load(posed[i]);
            else Matrix4f.mul(modelTransforms[p], posed[i], modelTransforms[i]);
        }
    }
    public void UpdateSkinTransforms() {
        for (int i = 0; i < skin.length; i++)
            Matrix4f.mul(modelTransforms[i], inverseBind[i], skin[i]);
    }
    public void Update() {
        updateTwistBone();
        applyBoneReParenting();
        updateModelTransforms();
        UpdateSkinTransforms();
    }

    public zombie.core.skinnedmodel.animation.AnimatorsBoneTransform getBoneTransformAt(int p0) { return null; }
    public zombie.core.skinnedmodel.animation.BoneTransform getBoneTransformAt(int p0, zombie.core.skinnedmodel.animation.BoneTransform p1) { return null; }
    public org.lwjgl.util.vector.Matrix4f GetPropBoneMatrix(int p0) { return null; }
    public boolean isBoneReparented(int p0) { return false; }
    public org.lwjgl.util.vector.Matrix4f getBoneTransform(int p0, org.lwjgl.util.vector.Matrix4f p1) { return null; }
    public org.lwjgl.util.vector.Matrix4f[] getSkinTransforms(zombie.core.skinnedmodel.model.SkinningData p0) { return null; }

    public zombie.core.skinnedmodel.animation.AnimatorsBoneTransform[] boneTransforms;
    public boolean doBlending;
    public boolean updateBones;
    public zombie.core.skinnedmodel.animation.AnimationBoneBinding getCounterRotationBone() { return null; }
    public float getDeferredAngleDelta() { return 0; }
    public float getExcessTwistAngle() { return 0; }
    public zombie.core.skinnedmodel.animation.AnimationMultiTrack getMultiTrack() { return null; }
    public float getRenderedAngle() { return 0; }
    public zombie.core.skinnedmodel.model.SkinningData getSkinningData() { return null; }
    public boolean isBoneCountMismatched(zombie.core.skinnedmodel.animation.BoneTransform[] p0) { return false; }
    public boolean isBoneTransformsNeedFirstFrame() { return false; }
    public boolean isRagdolling() { return false; }
    public boolean isReady() { return false; }
    public boolean isRecording() { return false; }
    public zombie.core.skinnedmodel.animation.AnimationTrack play(java.lang.String p0, boolean p1, boolean p2, float p3) { return null; }
    public void stopAll() {  }
}
