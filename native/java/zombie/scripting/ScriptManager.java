package zombie.scripting;

import java.util.ArrayList;
import java.util.HashMap;
import java.util.Map;
import java.util.Stack;
import java.util.concurrent.ConcurrentHashMap;
import pzre.bridge.Game;
import pzre.bridge.NativeCraftRecipes;
import zombie.scripting.entity.components.crafting.CraftRecipe;
import zombie.scripting.objects.EvolvedRecipe;
import zombie.scripting.objects.Item;
import zombie.scripting.objects.ModelScript;

/** Looks up items and craft recipes in PZ: RE. */
public final class ScriptManager {
    public static final ScriptManager instance = new ScriptManager();

    private final Map<String, Item> items = new HashMap<>();
    private final Map<String, CraftRecipe> recipes = new ConcurrentHashMap<>();
    private final Map<String, EvolvedRecipe> evolved = new ConcurrentHashMap<>();

    public Item getItem(String name) {
        return FindItem(name);
    }

    public Item FindItem(String name) {
        return FindItem(name, true);
    }

    public Item FindItem(String name, boolean moduleDefaultsToBase) {
        if (name == null || (!moduleDefaultsToBase && name.indexOf('.') < 0))
            return null;
        try {
            String nativeName = Game.resolveItemName(name);
            return nativeName == null ? null : items.computeIfAbsent(nativeName, ScriptManager::nativeItem);
        } catch (IllegalStateException ignored) {
            return items.get(name);
        }
    }

    public ArrayList<Item> getAllItems() {
        try {
            String[] names = Game.getItemNames();
            var result = new ArrayList<Item>(names.length);
            for (String name : names) {
                result.add(items.computeIfAbsent(name, ScriptManager::nativeItem));
            }
            return result;
        } catch (IllegalStateException ignored) {
            return new ArrayList<>(items.values());
        }
    }

    public ModelScript getModelScript(String name) {
        // Java preloading needs a stock model script. The fork resolves models in its renderer.
        return null;
    }

    public CraftRecipe getCraftRecipe(String name) {
        NativeCraftRecipes.Entry entry = NativeCraftRecipes.read(name);
        return entry == null ? null : recipes.computeIfAbsent(entry.name(), CraftRecipe::new);
    }

    public ArrayList<CraftRecipe> getAllCraftRecipes() {
        String[] names = NativeCraftRecipes.names();
        var result = new ArrayList<CraftRecipe>(names.length);
        for (String name : names)
            result.add(recipes.computeIfAbsent(name, CraftRecipe::new));
        return result;
    }

    public EvolvedRecipe getEvolvedRecipe(String name) {
        if (name == null) return null;
        String local = name.startsWith("Base.") ? name.substring(5) : name;
        for (String known : NativeCraftRecipes.evolvedNames())
            if (known.equals(local))
                return evolved.computeIfAbsent(known, EvolvedRecipe::new);
        return null;
    }

    public Stack<EvolvedRecipe> getAllEvolvedRecipes() {
        var result = new Stack<EvolvedRecipe>();
        for (String name : NativeCraftRecipes.evolvedNames())
            if (!name.isEmpty())
                result.add(evolved.computeIfAbsent(name, EvolvedRecipe::new));
        return result;
    }

    private static Item nativeItem(String name) {
        return new Item(Game.itemTypeName(name), Game.itemModuleName(name));
    }

    public java.util.ArrayList getAllGameSounds() { return null; }
    public java.util.ArrayList getAllModelScripts() { return new java.util.ArrayList(); }
}
