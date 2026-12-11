package zombie.core.skinnedmodel.population;

import java.util.ArrayList;
import java.util.List;
import java.util.Map;
import java.util.concurrent.ThreadLocalRandom;
import zombie.core.skinnedmodel.visual.ItemVisual;
import zombie.core.skinnedmodel.visual.ItemVisuals;

/** Authored garment choices recovered from the active fork wardrobe. */
public class Outfit implements Cloneable {
    record Garment(String name, String type) {}
    record Choice(float probability, List<Garment> options) {}

    public String name;
    public boolean top;
    public boolean pants;
    public boolean allowPantsHue;
    public boolean allowPantsTint;
    public boolean allowTopTint;
    public boolean allowTshirtDecal;
    private boolean silly;
    private List<Choice> choices = List.of();
    private Map<String, Garment> defaults = Map.of();

    public Outfit() {}

    Outfit(String name, boolean silly, boolean[] flags, List<Choice> choices, Map<String, Garment> defaults) {
        this.name = name;
        this.silly = silly;
        this.top = flags[0];
        this.pants = flags[1];
        this.allowPantsHue = flags[2];
        this.allowPantsTint = flags[3];
        this.allowTopTint = flags[4];
        this.allowTshirtDecal = flags[5];
        this.choices = List.copyOf(choices);
        this.defaults = defaults;
    }

    public String getName() { return name; }
    public boolean isEmpty() { return !top && !pants && choices.isEmpty(); }
    boolean isSilly() { return silly; }

    public void appendGarments(ItemVisuals target) {
        var random = ThreadLocalRandom.current();
        var selected = new ArrayList<Garment>();
        if (pants)
            selected.add(defaults.get(allowPantsHue ? "Pants_hue" : allowPantsTint ? "Pants_tint" : "Pants_texture"));
        if (top) {
            boolean shirt = random.nextBoolean();
            String style = !shirt ? "Vest" : allowTshirtDecal && random.nextInt(4) == 0 ? "TShirtDecal" : "TShirt";
            selected.add(defaults.get(style + (allowTopTint ? "_tint" : "_texture")));
        }
        for (Choice choice : choices) {
            if (!choice.options().isEmpty() && random.nextFloat() < choice.probability())
                selected.add(choice.options().get(random.nextInt(choice.options().size())));
        }
        for (Garment item : selected) {
            if (item == null) continue;
            var visual = new ItemVisual();
            visual.setClothingItemName(item.name());
            visual.setItemType(item.type());
            target.add(visual);
        }
    }

    @Override public Outfit clone() {
        try {
            return (Outfit) super.clone();
        } catch (CloneNotSupportedException impossible) {
            throw new AssertionError(impossible);
        }
    }
}
