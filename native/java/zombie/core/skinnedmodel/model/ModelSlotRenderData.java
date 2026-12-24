package zombie.core.skinnedmodel.model;

import zombie.core.skinnedmodel.ModelManager;

/** Per-slot render data used by mounted-animal camera mixins. */
public class ModelSlotRenderData {
    private boolean rendered;
    private boolean characterOutline;
    private final zombie.core.textures.ColorInfo outlineColor = new zombie.core.textures.ColorInfo();
    private boolean outlineBehindPlayer;

    public static ModelSlotRenderData init(ModelManager.ModelSlot slot) {
        return new ModelSlotRenderData();
    }

    public float alpha;
    public float ambientB;
    public float ambientG;
    public float ambientR;
    public float animPlayerAngle;
    public float centerOfMassY;
    public float finalScale;
    public boolean inVehicle;
    public float inVehicleX;
    public float inVehicleY;
    public float inVehicleZ;
    public zombie.core.skinnedmodel.model.ModelInstanceRenderDataList modelData;
    public zombie.core.skinnedmodel.ModelManager.ModelSlot modelSlot;
    public zombie.core.skinnedmodel.model.ModelInstanceTextureCreator textureCreator;
    public float vehicleAngleX;
    public float vehicleAngleY;
    public float vehicleAngleZ;
    public float x;
    public float y;
    public float z;
    public static zombie.core.skinnedmodel.model.ModelSlotRenderData alloc() { return null; }
    public boolean checkReady() { return false; }
    public void initModel(zombie.core.skinnedmodel.ModelManager.ModelSlot p0) {  }
    public void postRender() {  }
}
