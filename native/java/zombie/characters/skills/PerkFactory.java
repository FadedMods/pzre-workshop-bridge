package zombie.characters.skills;

import java.util.ArrayList;
import java.util.LinkedHashMap;
import java.util.Map;

public final class PerkFactory {
    public static final ArrayList<Perk> PerkList = new ArrayList<>();

    public static String getPerkName(Perk perk) { return perk.getName(); }
    public static Perk getPerk(Perk perk) { return perk; }

    public static final class Perk {
        private final String id;
        private final int index;

        private Perk(String id, int index) {
            this.id = id;
            this.index = index;
        }

        public String getId() { return id; }
        public String getName() { return id; }
        public int index() { return index; }
        public Perk getType() { return this; }
        @Override public String toString() { return id; }
    }

    public static final class Perks {
        private static final Map<String, Perk> names = new LinkedHashMap<>();

        public static final Perk None = register("None");
        public static final Perk Agility = register("Agility");
        public static final Perk Cooking = register("Cooking");
        public static final Perk Melee = register("Melee");
        public static final Perk Crafting = register("Crafting");
        public static final Perk Fitness = register("Fitness");
        public static final Perk Strength = register("Strength");
        public static final Perk Blunt = register("Blunt");
        public static final Perk Axe = register("Axe");
        public static final Perk Lightfoot = register("Lightfoot");
        public static final Perk Nimble = register("Nimble");
        public static final Perk Sprinting = register("Sprinting");
        public static final Perk Sneak = register("Sneak");
        public static final Perk Woodwork = register("Woodwork");
        public static final Perk Aiming = register("Aiming");
        public static final Perk Reloading = register("Reloading");
        public static final Perk Farming = register("Farming");
        public static final Perk Survivalist = register("Survivalist");
        public static final Perk Fishing = register("Fishing");
        public static final Perk Trapping = register("Trapping");
        public static final Perk Passiv = register("Passiv");
        public static final Perk Firearm = register("Firearm");
        public static final Perk PlantScavenging = register("PlantScavenging");
        public static final Perk Doctor = register("Doctor");
        public static final Perk Electricity = register("Electricity");
        public static final Perk Blacksmith = register("Blacksmith");
        public static final Perk MetalWelding = register("MetalWelding");
        public static final Perk Melting = register("Melting");
        public static final Perk Mechanics = register("Mechanics");
        public static final Perk Spear = register("Spear");
        public static final Perk Maintenance = register("Maintenance");
        public static final Perk SmallBlade = register("SmallBlade");
        public static final Perk LongBlade = register("LongBlade");
        public static final Perk SmallBlunt = register("SmallBlunt");
        public static final Perk Combat = register("Combat");
        public static final Perk Tailoring = register("Tailoring");
        public static final Perk Tracking = register("Tracking");
        public static final Perk Husbandry = register("Husbandry");
        public static final Perk FlintKnapping = register("FlintKnapping");
        public static final Perk Masonry = register("Masonry");
        public static final Perk Pottery = register("Pottery");
        public static final Perk Carving = register("Carving");
        public static final Perk Butchering = register("Butchering");
        public static final Perk Glassmaking = register("Glassmaking");
        public static final Perk FarmingCategory = register("FarmingCategory");
        public static final Perk PhysicalCategory = register("PhysicalCategory");
        public static final Perk MAX = register("MAX");

        private static Perk register(String name) {
            var perk = new Perk(name, PerkList.size());
            names.put(name, perk);
            PerkList.add(perk);
            return perk;
        }

        public static int getMaxIndex() { return MAX.index(); }
        public static Perk fromIndex(int index) { return index >= 0 && index <= getMaxIndex() ? PerkList.get(index) : null; }
        public static Perk FromString(String name) { return names.getOrDefault(name, MAX); }
    }
}
