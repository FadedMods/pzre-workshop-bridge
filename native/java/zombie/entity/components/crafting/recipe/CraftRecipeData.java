package zombie.entity.components.crafting.recipe;

import java.io.IOException;
import java.nio.ByteBuffer;
import java.util.ArrayList;
import java.util.List;
import se.krka.kahlua.vm.KahluaTable;
import zombie.characters.IsoGameCharacter;
import zombie.entity.components.crafting.CraftMode;
import zombie.entity.components.crafting.CraftRecipeMonitor;
import zombie.entity.components.resources.Resource;
import zombie.inventory.InventoryItem;
import zombie.inventory.ItemContainer;
import zombie.scripting.entity.components.crafting.CraftRecipe;
import zombie.scripting.entity.components.crafting.InputScript;
import zombie.scripting.entity.components.crafting.OutputScript;

public class CraftRecipeData {
    public static class InputScriptData {}
    public static class OutputScriptData {}

    public final ArrayList<InputScriptData> inputs = new ArrayList<>();
    private IsoGameCharacter character;
    private CraftRecipe recipe;

    public static CraftRecipeData Alloc(CraftMode mode, boolean a, boolean b, boolean c, boolean d) {
        return new CraftRecipeData(mode, a, b, c, d);
    }

    public static void Release(CraftRecipeData data) {}

    public CraftRecipeData(CraftMode mode, boolean a, boolean b, boolean c, boolean d) {}

    public void setMonitor(CraftRecipeMonitor monitor) {}
    public boolean isAllowInputItems() { return true; }
    public boolean isAllowOutputItems() { return true; }
    public boolean isAllowInputResources() { return true; }
    public boolean isAllowOutputResources() { return true; }
    public ItemDataList getToOutputItems() { return new ItemDataList(0); }
    public void reset() {}
    public void setCharacter(IsoGameCharacter character) { this.character = character; }
    public IsoGameCharacter getCharacter() { return this.character; }
    public void setRecipe(CraftRecipe recipe) { this.recipe = recipe; }
    public CraftRecipe getRecipe() { return this.recipe; }
    public InputScriptData getDataForInputScript(InputScript script) { return null; }
    protected OutputScriptData getDataForOutputScript(OutputScript script) { return null; }
    public InventoryItem getFirstManualInputFor(InputScript script) { return null; }
    public boolean canOfferInputItem(InventoryItem item) { return false; }
    public boolean canOfferInputItem(InventoryItem item, boolean b) { return false; }
    public boolean canOfferInputItem(InputScript script, InventoryItem item) { return false; }
    public boolean canOfferInputItem(InputScript script, InventoryItem item, boolean b) { return false; }
    public boolean offerAndReplaceInputItem(InventoryItem item) { return false; }
    public boolean offerAndReplaceInputItem(InputScriptData data, InventoryItem item) { return false; }
    public boolean offerInputItem(InputScript script, InventoryItem item) { return false; }
    public boolean offerInputItem(InputScript script, InventoryItem item, boolean b) { return false; }
    public boolean containsInputItem(InventoryItem item) { return false; }
    public boolean containsInputItem(InputScriptData data, InventoryItem item) { return false; }
    public boolean removeInputItem(InventoryItem item) { return false; }
    public boolean areAllInputItemsSatisfied() { return false; }
    public boolean luaCallOnTest() { return true; }
    public void luaCallOnStart() {}
    public void luaCallOnStart(IsoGameCharacter character) {}
    public void luaCallOnUpdate() {}
    public void luaCallOnCreate() {}
    public void luaCallOnCreate(IsoGameCharacter character) {}
    public void luaCallOnFailed() {}
    public boolean canPerform(IsoGameCharacter character, List<Resource> resources, List<InventoryItem> items, boolean b, ArrayList<ItemContainer> containers) { return false; }
    public boolean perform(IsoGameCharacter character, List<Resource> resources, List<InventoryItem> items, ArrayList<ItemContainer> containers) { return false; }
    public void processDestroyAndUsedItems(IsoGameCharacter character) {}
    public int getPossibleCraftCount(List<Resource> r1, List<InventoryItem> i1, List<Resource> r2, List<InventoryItem> i2, boolean b) { return 0; }
    public boolean canConsumeInputs(List<Resource> resources, List<InventoryItem> items, boolean a, boolean b) { return false; }
    public boolean canConsumeInputs(List<Resource> resources) { return false; }
    public boolean consumeInputs(List<Resource> resources) { return false; }
    public boolean consumeOnTickInputs(List<Resource> resources) { return false; }
    public boolean canCreateOutputs(List<Resource> resources) { return false; }
    public boolean createOutputs(List<Resource> resources) { return false; }
    public boolean canCreateOutputs(List<Resource> resources, IsoGameCharacter character) { return false; }
    public boolean createOutputs(List<Resource> resources, IsoGameCharacter character) { return false; }
    public boolean createOnTickOutputs(List<Resource> resources) { return false; }
    public boolean OnTestItem(InventoryItem item) { return true; }
    public boolean createRecipeOutputs(boolean b, List<Resource> resources, IsoGameCharacter character) { return false; }
    public void save(ByteBuffer bb) throws IOException {}
    public boolean load(ByteBuffer bb, int version, CraftRecipe recipe, boolean b) throws IOException { return false; }
    public KahluaTable getModData() { return null; }
    public String getModelHandOne() { return null; }
    public String getModelHandTwo() { return null; }
}
