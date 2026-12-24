package zombie.scripting.objects;

import pzre.bridge.Game;
import pzre.bridge.NativeWeapons;
import zombie.core.skinnedmodel.population.ClothingItem;
import zombie.core.skinnedmodel.population.OutfitManager;

/** Vanilla item identity and weight methods for native item definitions. */
public final class Item {
    private final String name;
    private final String module;
    private final String fullName;

    public Item(String name) {
        this(name, "Base");
    }

    public Item(String name, String module) {
        this.name = name;
        this.module = module;
        this.fullName = module + "." + name;
    }

    public String getName() { return name; }
    public String getModuleName() { return module; }
    public String getFullName() { return fullName; }
    public String getIcon() { return zombie.core.textures.Texture.itemIcon(fullName); }
    public zombie.core.textures.Texture getNormalTexture() {
        return zombie.core.textures.Texture.itemTexture(fullName);
    }
    public String getDisplayName() {
        String label = OutfitManager.instance.displayName(fullName);
        return label == null ? name : label;
    }
    public String getClothingItem() { return OutfitManager.instance.clothingModel(fullName); }
    public ClothingItem getClothingItemAsset() { return OutfitManager.instance.clothingItem(getClothingItem()); }
    public float getActualWeight() { return (float)Game.getItemWeight(fullName); }
    public void setActualWeight(float weight) { Game.setItemWeight(fullName, weight); }

    public AmmoType getAmmoType() {
        var definition = NativeWeapons.definition(0, 0, fullName);
        return definition == null ? null : definition.ammoType();
    }

    public String getSwingSound() { return NativeWeapons.sound(0, 0, fullName, false); }

    public void DoParam(String parameter) {
        if (parameter.isBlank()) return;
        int equals = parameter.indexOf('=');
        if (equals < 0)
            throw new IllegalArgumentException("Expected item parameter in Name = Value form");
        DoParam(parameter.substring(0, equals), parameter.substring(equals + 1));
    }

    public void DoParam(String parameter, String value) {
        if (!parameter.trim().equalsIgnoreCase("Weight"))
            throw new IllegalArgumentException("Item parameter is outside the implemented API");
        setActualWeight(Math.max(0, Float.parseFloat(value.trim())));
    }

    public java.lang.String getHerbalistType() { return null; }
    public boolean getObsolete() { return false; }
    public java.lang.String getWeaponSprite() { return null; }
    public java.lang.Boolean isCantEat() { return null; }
    public boolean isHidden() { return false; }
    public java.lang.Boolean isWorldRender() { return null; }
}
