package zombie.scripting.entity.components.crafting;

import pzre.bridge.NativeCraftRecipes;

public final class CraftRecipe {
    private final String name;

    public CraftRecipe(String name) { this.name = name; }

    public String getName() { return name; }
    public String getCategory() { return entry().category(); }
    public int getTime() { return entry().time(); }
    public int getInputCount() { return entry().inputCount(); }
    public int getOutputCount() { return entry().outputCount(); }

    private NativeCraftRecipes.Entry entry() {
        NativeCraftRecipes.Entry value = NativeCraftRecipes.read(name);
        if (value == null)
            throw new IllegalStateException("Craft recipe is unavailable in the current registry: " + name);
        return value;
    }

    public static class RequiredSkill {
        private final zombie.characters.skills.PerkFactory.Perk perk = null;
        private final int level = 0;
        public RequiredSkill(zombie.characters.skills.PerkFactory.Perk p0, int p1) { }
        public zombie.characters.skills.PerkFactory.Perk getPerk() { return null; }
        public int getLevel() { return 0; }
    }

    public static class XpAward {
        private final zombie.characters.skills.PerkFactory.Perk perk = null;
        private final int amount = 0;
        public XpAward(zombie.characters.skills.PerkFactory.Perk p0, int p1) { }
        public zombie.characters.skills.PerkFactory.Perk getPerk() { return null; }
        public int getAmount() { return 0; }
    }
}
