package zombie.characters.CharacterTimedActions;

import zombie.characters.IsoGameCharacter;
import zombie.inventory.InventoryItem;

/** Item and model-name overrides exposed by the current action. */
public class BaseAction {
    public final IsoGameCharacter character;
    public boolean overrideHandModels;
    private InventoryItem primaryHandItem;
    private InventoryItem secondaryHandItem;
    private String primaryHandMdl;
    private String secondaryHandMdl;

    public BaseAction(IsoGameCharacter character) { this.character = character; }
    public InventoryItem getPrimaryHandItem() { return primaryHandItem; }
    public InventoryItem getSecondaryHandItem() { return secondaryHandItem; }
    public String getPrimaryHandMdl() { return primaryHandMdl; }
    public String getSecondaryHandMdl() { return secondaryHandMdl; }

    public void setOverrideHandModelsObject(Object primary, Object secondary, boolean resetModel) {
        primaryHandItem = primary instanceof InventoryItem item ? item : null;
        secondaryHandItem = secondary instanceof InventoryItem item ? item : null;
        primaryHandMdl = primary instanceof String model ? model : null;
        secondaryHandMdl = secondary instanceof String model ? model : null;
        overrideHandModels = true;
    }
    public void setOverrideHandModels(InventoryItem primary, InventoryItem secondary, boolean resetModel) {
        setOverrideHandModelsObject(primary, secondary, resetModel);
    }
    public void setOverrideHandModels(InventoryItem primary, InventoryItem secondary) {
        setOverrideHandModels(primary, secondary, true);
    }
    public void setOverrideHandModelsString(String primary, String secondary, boolean resetModel) {
        setOverrideHandModelsObject(primary, secondary, resetModel);
    }
    public void setOverrideHandModelsString(String primary, String secondary) {
        setOverrideHandModelsString(primary, secondary, true);
    }

    public float currentTime;
    public int maxTime;
    public float getJobDelta() { return 0; }
    public boolean isPathfinding() { return false; }
}
