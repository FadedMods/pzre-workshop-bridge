package zombie.entity.components.crafting.recipe;

import java.util.Objects;
import pzre.bridge.NativeCraftRecipes;
import zombie.characters.IsoGameCharacter;
import zombie.entity.components.crafting.CraftBench;
import zombie.iso.IsoGridSquare;
import zombie.iso.IsoObject;
import zombie.scripting.entity.components.crafting.CraftRecipe;

/** Stock handcrafting entry points backed by the active native recipe queue. */
public class HandcraftLogic {
    private final IsoGameCharacter player;
    private final CraftBench craftBench;
    private final IsoObject isoObject;
    private CraftRecipe recipe;
    private CraftRecipe lastSelectedRecipe;

    public HandcraftLogic(IsoGameCharacter player, CraftBench bench, IsoObject object) {
        this.player = Objects.requireNonNull(player);
        craftBench = bench;
        isoObject = object != null || bench == null ? object : bench.station();
    }

    public IsoGameCharacter getPlayer() { return player; }
    public CraftBench getCraftBench() { return craftBench; }
    public IsoObject getIsoObject() { return isoObject; }
    public CraftRecipe getLastSelectedRecipe() { return lastSelectedRecipe; }
    public void setLastSelectedRecipe(CraftRecipe value) { lastSelectedRecipe = value; }

    public void setRecipe(CraftRecipe value) {
        if (value == recipe) return;
        setLastSelectedRecipe(value);
        recipe = value;
    }

    public boolean canCharacterPerformRecipe(CraftRecipe selected) {
        IsoGridSquare square = player.getCurrentSquare();
        return selected != null && square != null &&
                NativeCraftRecipes.canCraft(square.nativeWorldRevision(), selected.getName());
    }

    public boolean performCurrentRecipe() {
        IsoGridSquare square = player.getCurrentSquare();
        return recipe != null && square != null && (isoObject == null || isCharacterInRangeOfWorkbench()) &&
                NativeCraftRecipes.queueCraft(square.nativeWorldRevision(), recipe.getName());
    }

    public boolean isCharacterInRangeOfWorkbench() {
        IsoGridSquare square = isoObject == null ? null : isoObject.getSquare();
        return square != null && (int)Math.floor(player.getZ()) == square.getZ() &&
                Math.hypot(square.getX() + 0.5 - player.getX(), square.getY() + 0.5 - player.getY()) < 3;
    }

    public IsoObject findCraftSurface(IsoGameCharacter character, int radius) {
        IsoGridSquare here = character.getCurrentSquare();
        if (here == null || radius <= 0) return null;
        var cell = here.getCell();
        if (cell == null) return null;
        // Native handcrafting reaches only the current and adjoining tiles.
        for (int dx = -1; dx <= 1 && dx < radius; dx++) {
            for (int dy = -1; dy <= 1 && dy < radius; dy++) {
                IsoGridSquare square = cell.getGridSquare(here.getX() + dx, here.getY() + dy, here.getZ());
                if (!here.canReachTo(square)) continue;
                for (IsoObject object : square.getObjects()) {
                    if (object.isGenericCraftingSurface()) return object;
                }
            }
        }
        return null;
    }
}
