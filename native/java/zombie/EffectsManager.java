package zombie;

import zombie.characters.IsoGameCharacter;
import zombie.core.skinnedmodel.ModelManager;
import zombie.core.skinnedmodel.model.ModelInstanceRenderData;
import zombie.core.skinnedmodel.model.ModelInstanceRenderDataList;

/** Stock effect list ballistics mods can observe. */
public final class EffectsManager {
    public static final EffectsManager instance = new EffectsManager();

    public void startMuzzleFlash(IsoGameCharacter character, int hand) {}

    public void initMuzzleFlashModel(ModelInstanceRenderData data, IsoGameCharacter character,
            ModelInstanceRenderDataList list, ModelManager.ModelSlot slot) {}
}
