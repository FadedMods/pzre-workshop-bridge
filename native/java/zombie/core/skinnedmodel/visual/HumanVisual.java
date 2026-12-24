package zombie.core.skinnedmodel.visual;

import java.util.Objects;
import zombie.core.ImmutableColor;
import zombie.core.skinnedmodel.population.Outfit;
import zombie.core.skinnedmodel.population.OutfitManager;

/** Model appearance authored by a descriptor or by a survivor before rendering. */
public class HumanVisual extends BaseVisual {
    private final IHumanVisual owner;
    private String hairModel;
    private String beardModel;
    private ImmutableColor hairColor;
    private ImmutableColor beardColor;
    private ImmutableColor naturalHairColor;
    private ImmutableColor naturalBeardColor;
    private ImmutableColor skinColor = ImmutableColor.white;
    private int skinTexture = -1;
    protected String skinTextureName;
    private Outfit outfit;

    public HumanVisual(IHumanVisual owner) {
        this.owner = Objects.requireNonNull(owner, "owner");
    }

    public boolean isFemale() { return owner.isFemale(); }
    public boolean isZombie() { return owner.isZombie(); }
    public boolean isSkeleton() { return owner.isSkeleton(); }

    public String getHairModel() { return hairModel; }
    public void setHairModel(String model) { hairModel = model; }

    public String getBeardModel() {
        if (isFemale())
            beardModel = null;
        return beardModel;
    }

    public void setBeardModel(String model) { beardModel = model; }

    public ImmutableColor getHairColor() { return hairColor; }

    public void setHairColor(ImmutableColor color) {
        if (beardColor == null)
            beardColor = new ImmutableColor(hairColor);
        hairColor = color;
    }

    public ImmutableColor getBeardColor() {
        if (beardColor == null)
            beardColor = hairColor;
        return beardColor;
    }

    public void setBeardColor(ImmutableColor color) { beardColor = color; }

    public ImmutableColor getNaturalHairColor() {
        if (naturalHairColor == null)
            naturalHairColor = hairColor;
        return naturalHairColor;
    }

    public void setNaturalHairColor(ImmutableColor color) { naturalHairColor = color; }

    public ImmutableColor getNaturalBeardColor() {
        if (naturalBeardColor == null)
            naturalBeardColor = getNaturalHairColor();
        return naturalBeardColor;
    }

    public void setNaturalBeardColor(ImmutableColor color) { naturalBeardColor = color; }

    public String getSkinTexture() {
        if (skinTextureName != null)
            return skinTextureName;
        if (isZombie() || skinTexture < 0 || skinTexture > 5)
            return null;
        if (skinTexture == 5)
            skinTexture = 4;
        return (isFemale() ? "FemaleBody0" : "MaleBody0") + (skinTexture + 1);
    }

    public String getAssignedSkinTexture() { return skinTextureName; }
    public void setSkinTextureName(String name) { skinTextureName = name; }

    public int getSkinTextureIndex() { return skinTexture; }
    public void setSkinTextureIndex(int index) { skinTexture = index; }

    public ImmutableColor getSkinColor() { return skinColor; }
    public void setSkinColor(ImmutableColor color) { skinColor = color; }

    public Outfit getOutfit() { return outfit; }
    public void setOutfit(Outfit value) { outfit = value; }

    public void dressInNamedOutfit(String name, ItemVisuals items) { dressInNamedOutfit(name, items, true); }

    public void dressInNamedOutfit(String name, ItemVisuals items, boolean clear) {
        Objects.requireNonNull(items);
        if (clear) items.clear();
        Outfit selected = OutfitManager.instance.GetSpecificOutfit(isFemale(), name);
        if (selected == null) return;
        selected.appendGarments(items);
        outfit = selected;
    }

    @Override
    public void clear() {
        hairModel = null;
        beardModel = null;
        hairColor = null;
        beardColor = null;
        naturalHairColor = null;
        naturalBeardColor = null;
        skinColor = ImmutableColor.white;
        skinTexture = -1;
        skinTextureName = null;
        outfit = null;
    }

    @Override
    public void copyFrom(BaseVisual source) {
        if (source == null) {
            clear();
            return;
        }
        if (!(source instanceof HumanVisual visual))
            throw new IllegalArgumentException("A human visual requires human appearance data");
        hairModel = visual.hairModel;
        beardModel = visual.beardModel;
        hairColor = visual.hairColor;
        beardColor = visual.beardColor;
        naturalHairColor = visual.naturalHairColor;
        naturalBeardColor = visual.naturalBeardColor;
        skinColor = visual.skinColor;
        skinTexture = visual.skinTexture;
        skinTextureName = visual.skinTextureName;
        outfit = visual.outfit;
    }

    public float getBlood(zombie.characterTextures.BloodBodyPartType p0) { return 0; }
    public zombie.core.skinnedmodel.visual.ItemVisuals getBodyVisuals() { return null; }
    public float getDirt(zombie.characterTextures.BloodBodyPartType p0) { return 0; }
}
