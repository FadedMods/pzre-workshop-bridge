import zombie.core.skinnedmodel.animation.AnimationPlayer;
import org.lwjgl.util.vector.Matrix4f;
import org.lwjgl.util.vector.Vector3f;

public class AnimationPlayerCheck {
    static void near(float a, float b) {
        if (!(Math.abs(a - b) < 0.0001)) throw new AssertionError(a + " != " + b);
    }
    public static void main(String[] args) {
        var ap = new AnimationPlayer();
        var bind = new Matrix4f().translate(new Vector3f(-1,0,0));
        ap.bindSkeleton(new String[]{"root","spine","hand"},new int[]{-1,0,1},
                new Matrix4f[]{new Matrix4f(),new Matrix4f(),bind});
        ap.setLocalPose(2,new Matrix4f().translate(new Vector3f(1,0,0)));
        ap.setTwistBones("root","spine","missing","root");
        ap.setTargetAngle(2);
        for(int i=0;i<4;i++) {
            ap.Update();
            near(ap.getModelTransformAt(2).m32,-1);
            near(ap.skinMatrix(2).m32,0);
        }
        ap.addBoneReparent("hand","root");
        ap.Update();
        near(ap.getModelTransformAt(2).m32,-0.7071068f);
        ap.setAngle(3.1f);
        ap.setTargetAngle(-3.1f);
        ap.Update();
        near(ap.getTwistAngle(),0.0831853f);
        try { ap.addBoneReparent("root","hand"); throw new AssertionError(); }
        catch(IllegalArgumentException expected) {}
        System.out.println("Twist wrap, clamp, pose stability, reparent, cycle check and inverse bind passed");
    }
}
