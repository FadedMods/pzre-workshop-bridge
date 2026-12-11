package zombie.core.skinnedmodel;

/** Render-data record whose camera init rider mods replace. */
public class ModelCameraRenderData {
    public float x;
    public float y;
    public float z;

    public static ModelCameraRenderData init(ModelCamera camera, ModelManager.ModelSlot slot) {
        return new ModelCameraRenderData();
    }
}
