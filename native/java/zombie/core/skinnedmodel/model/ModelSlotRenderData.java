package zombie.core.skinnedmodel.model;

import zombie.core.skinnedmodel.ModelManager;

/** Per-slot render data used by mounted-animal camera mixins. */
public class ModelSlotRenderData {
    public static ModelSlotRenderData init(ModelManager.ModelSlot slot) {
        return new ModelSlotRenderData();
    }
}
