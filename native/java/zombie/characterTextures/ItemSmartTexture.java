package zombie.characterTextures;

import zombie.core.Color;
import zombie.core.textures.SmartTexture;

/** Bridge-provided stock item smart texture for the PZ:RE fork. */
public final class ItemSmartTexture extends SmartTexture {
    public static final int DecalOverlayCategory = 1;
    public static final int FluidOverlayCategory = 2;

    private final String texName;
    private float dirtLevel;
    private float bloodLevel;

    public ItemSmartTexture(String texName) {
        super();
        this.texName = texName;
    }

    public ItemSmartTexture(String texName, float alpha) {
        super();
        this.texName = texName;
    }

    public String getTexName() { return texName; }
    public float getDirtLevel() { return dirtLevel; }
    public float getBloodLevel() { return bloodLevel; }
    public void setDenimPatches(BloodBodyPartType part) { }
    public void setLeatherPatches(BloodBodyPartType part) { }
    public void setBasicPatches(BloodBodyPartType part) { }
    public void setFluid(String texture, String mask, float level, int category, Color color) { }
    public void setTintMask(String texture, String mask, int category, Color color) { }
    public void setBlood(String texture, BloodBodyPartType part, float level) { bloodLevel = level; }
    public void setBlood(String texture, String part, float level, int category) { bloodLevel = level; }
    public float addBlood(String texture, BloodBodyPartType part, float amount) {
        bloodLevel += amount;
        return bloodLevel;
    }
    public float addDirt(String texture, BloodBodyPartType part, float amount) {
        dirtLevel += amount;
        return dirtLevel;
    }
    public float addBlood(String texture, String part, float amount, int category) {
        bloodLevel += amount;
        return bloodLevel;
    }
    public float addDirt(String texture, String part, float amount, int category) {
        dirtLevel += amount;
        return dirtLevel;
    }
    public void removeBlood() { bloodLevel = 0f; }
    public void removeDirt() { dirtLevel = 0f; }
    public void removeBlood(BloodBodyPartType part) { bloodLevel = 0f; }
    public void removeDirt(BloodBodyPartType part) { dirtLevel = 0f; }
}
