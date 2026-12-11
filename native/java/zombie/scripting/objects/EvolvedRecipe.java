package zombie.scripting.objects;

import pzre.bridge.NativeActors;
import pzre.bridge.NativeCraftRecipes;
import pzre.bridge.NativeTransactions;
import zombie.characters.IsoGameCharacter;
import zombie.characters.IsoPlayer;
import zombie.inventory.InventoryItem;
import zombie.scripting.ScriptManager;

/** A recipe from the fork's evolved cooking registry. */
public class EvolvedRecipe {
    private final String name;

    public EvolvedRecipe(String name) { this.name = name; }

    public String getName() { return name; }

    public InventoryItem addItem(InventoryItem base, InventoryItem ingredient, IsoGameCharacter actor) {
        if (actor == null || actor != IsoPlayer.getInstance() || actor.isDead() || base == null || ingredient == null)
            return null;
        var player = NativeActors.localPlayer();
        if (player == null || !base.belongsToWorld(player.world()) || !ingredient.belongsToWorld(player.world()))
            return null;
        return NativeCraftRecipes.addEvolvedIngredient(player.world(), name, base.getID(), ingredient.getID());
    }

    private static void dispatchNativeAdd(long world, String name, int base, int ingredient) {
        var actor = IsoPlayer.getInstance();
        var recipe = ScriptManager.instance.getEvolvedRecipe(name);
        if (actor != null && recipe != null)
            recipe.addItem(NativeTransactions.item(world, base), NativeTransactions.item(world, ingredient), actor);
    }
}
