package zombie.core.skinnedmodel;

import zombie.characters.IsoGameCharacter;
import zombie.core.skinnedmodel.model.Model;

/** Model slots drawn by the character preview and rider camera. */
public final class ModelManager {
    public static final ModelManager instance = new ModelManager();

    public static final class ModelSlot {
        public IsoGameCharacter character;
    }

    public void DoCharacterModelEquipped(IsoGameCharacter character, ModelSlot slot) {}

    public void DoCharacterModelParts(IsoGameCharacter character, ModelSlot slot) {}

    public Model getLoadedModel(String name) {
        // The fork's Vulkan model cache has no stock Java model handles.
        return null;
    }
}
