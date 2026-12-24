package zombie.core.skinnedmodel.population;

import java.util.ArrayList;
import java.util.List;

/** Clothing mesh and texture choices from the active fork wardrobe. */
public final class ClothingItem {
    public final String mame;
    public final String maleModel;
    public final String femaleModel;
    public final ArrayList<String> baseTextures;
    public final ArrayList<String> textureChoices;
    public final boolean allowRandomTint;
    public final boolean allowRandomHue;

    ClothingItem(String name, String maleModel, String femaleModel, List<String> base, List<String> variants,
                 boolean allowRandomTint, boolean allowRandomHue) {
        mame = name;
        this.maleModel = maleModel;
        this.femaleModel = femaleModel;
        baseTextures = new ArrayList<>(base);
        textureChoices = new ArrayList<>(variants);
        this.allowRandomTint = allowRandomTint;
        this.allowRandomHue = allowRandomHue;
    }

    public ArrayList<String> getBaseTextures() { return baseTextures; }
    public ArrayList<String> getTextureChoices() { return textureChoices; }
    public boolean getAllowRandomTint() { return allowRandomTint; }
    public boolean getAllowRandomHue() { return allowRandomHue; }
    public boolean hasModel() { return maleModel != null || femaleModel != null; }
    public String getModel(boolean female) { return female ? femaleModel : maleModel; }
    public String getMaleModel() { return maleModel; }
    public String getFemaleModel() { return femaleModel; }
    public String GetATexture() {
        var textures = hasModel() ? textureChoices : baseTextures;
        return textures.isEmpty() ? null : textures.get(0);
    }
    @Override public String toString() { return mame; }

    public java.util.ArrayList masks;
    public java.lang.String masksFolder;
    public java.lang.String underlayMasksFolder;
}
