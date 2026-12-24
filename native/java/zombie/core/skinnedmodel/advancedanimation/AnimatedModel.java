package zombie.core.skinnedmodel.advancedanimation;

import pzre.bridge.NativeAnimation;
import zombie.characters.IsoGameCharacter;
import zombie.characters.SurvivorDesc;
import zombie.iso.IsoDirections;
import zombie.iso.Vector2;
import zombie.iso.objects.ShadowParams;

public final class AnimatedModel {
    public static final class AnimatedModelInstanceRenderData {
    
        public java.nio.FloatBuffer matrixPalette;
        public org.joml.Matrix4f xfrm;
        public void initModel(zombie.core.skinnedmodel.model.ModelInstance p0, zombie.core.skinnedmodel.advancedanimation.AnimatedModel.AnimatedModelInstanceRenderData p1) {  }
        public zombie.core.skinnedmodel.advancedanimation.AnimatedModel.AnimatedModelInstanceRenderData transformToParent(zombie.core.skinnedmodel.advancedanimation.AnimatedModel.AnimatedModelInstanceRenderData p0) { return null; }
}

    private static final class PreviewPose {
        double yaw;
    }

    // Build 42 mods look this field up reflectively. Only the live preview pose is represented here.
    private final PreviewPose modelInstance = new PreviewPose();
    private final NativeAnimation.Variables variables = new NativeAnimation.Variables(null);
    private IsoGameCharacter character;
    private String animSetName = "player";
    private String state = "idle";
    private boolean animate = true;

    public IAnimationVariableSlot setVariable(String name, String value) { return variables.set(name, value); }
    public IAnimationVariableSlot setVariable(String name, boolean value) { return variables.set(name, value); }
    public IAnimationVariableSlot setVariable(String name, float value) { return variables.set(name, value); }
    public IAnimationVariableSlot getVariable(String name) { return variables.getVariable(name); }
    public Iterable<IAnimationVariableSlot> getGameVariables() { return variables.getGameVariables(); }
    public void clearVariable(String name) { variables.clear(name); }
    public void clearVariables() { variables.clear(); }
    public void setCharacter(IsoGameCharacter value) { if (value != null) character = value; }
    public IsoGameCharacter getCharacter() { return character; }
    public void setSurvivorDesc(SurvivorDesc value) { if (value != null) character = value.getInstance(); }
    public void setAnimSetName(String value) { animSetName = value; }
    public String GetAnimSetName() { return animSetName; }
    public void setState(String value) { state = value; }
    public String getState() { return state; }
    public void setAnimate(boolean value) { animate = value; }
    public boolean isAnimate() { return animate; }

    public void setAngle(Vector2 direction) {
        Vector2 south = IsoDirections.S.ToVector();
        modelInstance.yaw = Math.IEEEremainder(
                Math.atan2(direction.y, direction.x) - Math.atan2(south.y, south.x), 2 * Math.PI);
    }

    public double previewYaw() {
        return modelInstance.yaw;
    }

    public ShadowParams calculateShadowParams(ShadowParams params, boolean ground) {
        return params == null ? new ShadowParams() : params;
    }

    public void DrawCharSingular(AnimatedModelInstanceRenderData posed) {}

    public void update() {}

    public zombie.core.skinnedmodel.animation.AnimationPlayer getAnimationPlayer() { return null; }
    public zombie.core.skinnedmodel.visual.HumanVisual getHumanVisual() { return null; }
    public zombie.core.skinnedmodel.model.ModelInstance getModelInstance() { return null; }
    public float getScale() { return 0; }
    public zombie.core.skinnedmodel.visual.BaseVisual getVisual() { return null; }
    public boolean isReadyToRender() { return false; }
    public void releaseAnimationPlayer() {  }
    public void setGrappleable(zombie.core.skinnedmodel.IGrappleable p0) {  }
    public void setModelData(zombie.core.skinnedmodel.visual.BaseVisual p0, zombie.core.skinnedmodel.visual.ItemVisuals p1) {  }
    public void setPrimaryHandModelName(java.lang.String p0) {  }
    public void setSecondaryHandModelName(java.lang.String p0) {  }
    public void setTrackTime(float p0) {  }
}
