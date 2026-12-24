package zombie.inventory;

import java.nio.ByteBuffer;
import pzre.bridge.ItemHeadConditions;
import pzre.bridge.NativeLua;
import pzre.bridge.NativeSurvivorEquipment;
import pzre.bridge.NativeTransactions;
import pzre.bridge.NativeWeapons;
import se.krka.kahlua.vm.KahluaTable;
import zombie.core.ImmutableColor;
import zombie.core.skinnedmodel.population.ClothingItem;
import zombie.core.skinnedmodel.population.OutfitManager;
import zombie.core.skinnedmodel.visual.ItemVisual;
import zombie.entity.GameEntity;
import zombie.entity.components.fluids.FluidContainer;
import zombie.iso.objects.IsoWorldInventoryObject;
import zombie.scripting.ScriptManager;
import zombie.scripting.objects.Item;
import zombie.scripting.objects.AmmoType;
import zombie.scripting.objects.ResourceLocation;
import zombie.scripting.objects.ItemBodyLocation;

/** The item identity owned by the fork's inventory registry. */
public class InventoryItem extends GameEntity {
    private static final String HEAD_CONDITION = "pzre.item.headCondition";
    private long world;
    private int id;
    private String detachedType;
    private Integer detachedCondition;
    private boolean detachedFavorite;
    private KahluaTable detachedData;
    private Integer detachedAmmoCount;
    private Integer detachedUses;
    private NativeWeapons.Definition weaponDefinition;
    private ItemVisual visual;
    private FluidContainer fluidContainer;
    private long clothingAppearance = Long.MIN_VALUE;
    private int stagedTint = -2;
    private int stagedTexture = -2;

    public InventoryItem(long world, int id) {
        this.world = world;
        this.id = id;
    }

    protected InventoryItem(String fullType) { detachedType = fullType; }

    public int getID() { return id; }

    public boolean belongsToWorld(long world) { return id != 0 && this.world == world; }

    protected boolean isDetached() { return id == 0 && detachedType != null; }
    protected final long nativeWorld() { return world; }

    protected final void bindExistingInventoryItem(long world, int id) {
        this.world = world;
        this.id = id;
        finishInventoryBinding();
    }

    void prepareInventoryBinding(long world, int id) {
        if (detachedCondition != null && !NativeSurvivorEquipment.setCondition(world, id, detachedCondition))
            throw new IllegalStateException("Could not adopt native item condition");
        if (detachedFavorite && !NativeSurvivorEquipment.setFavorite(world, id, true))
            throw new IllegalStateException("Could not adopt native item favorite status");
        if (detachedAmmoCount != null && !NativeWeapons.setAmmo(world, id, detachedAmmoCount))
            throw new IllegalStateException("Could not adopt native item ammunition");
        if ((stagedTint != -2 || stagedTexture != -2) &&
                !NativeSurvivorEquipment.writeClothingAppearance(world, id, stagedTint, stagedTexture))
            throw new IllegalStateException("Could not adopt the garment's appearance");
        applyDetachedWeaponState(world, id);
        if (detachedData != null)
            NativeLua.adoptItemModData(world, id, detachedData);
        this.world = world;
        this.id = id;
    }

    void finishInventoryBinding() {
        detachedType = null;
        detachedCondition = null;
        detachedFavorite = false;
        detachedData = null;
        detachedAmmoCount = null;
        stagedTint = stagedTexture = -2;
        weaponDefinition = null;
        clearDetachedWeaponState();
    }

    void cancelInventoryBinding() {
        world = 0;
        id = 0;
        weaponDefinition = null;
        clothingAppearance = Long.MIN_VALUE;
        fluidContainer = null;
    }

    protected void applyDetachedWeaponState(long world, int id) {
        if (detachedUses != null && !NativeWeapons.setUses(world, id, detachedUses))
            throw new IllegalStateException("Could not adopt native item uses");
    }
    protected void clearDetachedWeaponState() { detachedUses = null; }

    protected final NativeWeapons.Definition weaponDefinition() {
        if (weaponDefinition == null) weaponDefinition = NativeWeapons.definition(world, id, detachedType);
        if (weaponDefinition == null)
            throw new IllegalStateException("The item requires its current native ammunition definition");
        return weaponDefinition;
    }

    public int getMaxAmmo() { return weaponDefinition().maxAmmo(); }

    // Keep Lua and Java round choices on the item, including detached items that
    // will later transfer their ModData into a live container.
    public AmmoType getAmmoType() {
        if (hasModData()) {
            var data = getModData();
            var value = data.rawget("pzre.weapon.ammo");
            if (Boolean.FALSE.equals(value)) return null;
            if (value instanceof String id) {
                var key = ResourceLocation.of(id);
                var type = AmmoType.get(key);
                if (type == null && data.rawget("pzre.weapon.ammoItem") instanceof String item
                        && !ResourceLocation.DEFAULT_NAMESPACE.equals(key.getNamespace()))
                    type = AmmoType.register(id, item);
                return type;
            }
        }
        return weaponDefinition().ammoType();
    }

    public void setAmmoType(AmmoType value) {
        var data = getModData();
        data.rawset("pzre.weapon.ammo", value == null ? Boolean.FALSE : value.toString());
        data.rawset("pzre.weapon.ammoItem", value == null ? null : value.getItemKey());
    }

    public int getMaxUses() {
        int count = isDetached() ? -1 : NativeTransactions.readItemUses(world, id, true);
        return count >= 0 ? count : weaponDefinition().maxUses();
    }

    public int getCurrentUses() {
        if (isDetached()) return detachedUses == null ? getMaxUses() : detachedUses;
        int count = NativeTransactions.readItemUses(world, id, false);
        if (count < 0) count = NativeWeapons.readUses(world, id);
        if (count < 0) throw new IllegalStateException("Item uses require the current native item");
        return count;
    }

    public void setCurrentUses(int count) {
        if (isDetached()) {
            detachedUses = Math.max(0, count);
            return;
        }
        boolean changed = NativeTransactions.readItemUses(world, id, true) >= 0
                ? NativeTransactions.setItemUses(world, id, count)
                : NativeWeapons.setUses(world, id, count);
        if (!changed)
            throw new IllegalStateException("Could not change the native item uses");
    }

    public float getCurrentUsesFloat() {
        int max = getMaxUses();
        return max == 0 ? 0f : getCurrentUses() / (float) max;
    }

    public void setCurrentUsesFloat(float amount) {
        if (!Float.isFinite(amount)) throw new IllegalArgumentException("Item uses must be finite");
        setCurrentUses(Math.round(Math.max(0f, Math.min(1f, amount)) * getMaxUses()));
    }

    public Item getScriptItem() { return ScriptManager.instance.getItem(getFullType()); }

    private zombie.core.textures.Texture texture;
    public zombie.core.textures.Texture getTexture() {
        return texture == null ? zombie.core.textures.Texture.itemTexture(getFullType()) : texture;
    }
    public void setTexture(zombie.core.textures.Texture value) { texture = value; }

    public String getDisplayName() {
        String name = OutfitManager.instance.displayName(getFullType());
        return name == null ? getType() : name;
    }

    public int getCurrentAmmoCount() {
        if (isDetached()) return detachedAmmoCount == null ? 0 : detachedAmmoCount;
        int count = NativeWeapons.readAmmo(world, id);
        if (count < 0) throw new IllegalStateException("Ammunition requires its current native item");
        return count;
    }

    public void setCurrentAmmoCount(int count) {
        if (isDetached()) detachedAmmoCount = Math.max(0, Math.min(getMaxAmmo(), count));
        else if (!NativeWeapons.setAmmo(world, id, count))
            throw new IllegalStateException("Could not change the native ammunition count");
    }

    public ItemContainer getContainer() {
        return isDetached() ? null : NativeTransactions.container(world, NativeTransactions.itemData(world, id).owner());
    }

    private IsoWorldInventoryObject worldItem;

    public IsoWorldInventoryObject getWorldItem() {
        if (isDetached()) return null;
        // A floor reference can go stale between Lua callbacks. Check the native
        // floor before returning it, including after a container transfer.
        var linked = worldItem;
        if (linked != null && linked.getSquare() != null && linked.getItem() == this) return linked;
        return NativeTransactions.worldItem(world, id);
    }

    public void setWorldItem(IsoWorldInventoryObject object) {
        if (object != null && object.getItem() != this)
            throw new IllegalArgumentException("Floor object belongs to a different item");
        worldItem = object;
    }

    public String getFullType() { return isDetached() ? detachedType : NativeTransactions.itemFullType(world, id); }

    public FluidContainer getFluidContainer() {
        if (isDetached() || NativeTransactions.itemFluid(world, id) == null) return null;
        if (fluidContainer == null) fluidContainer = new FluidContainer(this, world, id);
        return fluidContainer;
    }

    public FluidContainer getFluidContainerFromSelfOrWorldItem() { return getFluidContainer(); }

    public boolean isSealed() {
        var fluid = isDetached() ? null : NativeTransactions.itemFluid(world, id);
        return fluid != null && fluid.sealed();
    }

    public ItemBodyLocation getBodyLocation() {
        String location = isDetached() ? NativeSurvivorEquipment.definitionBodyLocation(detachedType) :
                NativeSurvivorEquipment.readBodyLocation(world, id);
        return location == null ? null : ItemBodyLocation.register(location);
    }

    public ItemVisual getVisual() {
        if (visual == null || visual.getInventoryItem() != this) {
            String type = getFullType();
            String model = OutfitManager.instance.clothingModel(type);
            if (model == null) return null;
            visual = new ItemVisual();
            visual.setItemType(type);
            visual.setClothingItemName(model);
            visual.bindLiveVisual(this);
        }
        if (!isDetached()) {
            long appearance = NativeSurvivorEquipment.readClothingAppearance(world, id);
            if (appearance >= 0 && appearance != clothingAppearance) {
                clothingAppearance = appearance;
                int tint = (int) appearance - 1;
                visual.tint = tint < 0 ? null : new ImmutableColor(((tint >>> 16) & 255) / 255f,
                        ((tint >>> 8) & 255) / 255f, (tint & 255) / 255f);
                ClothingItem definition = visual.getClothingItem();
                int variant = (int) (appearance >>> 32) - 1;
                boolean model = definition != null && definition.hasModel();
                visual.baseTexture = model ? -1 : variant;
                visual.textureChoice = model ? variant : -1;
            }
        }
        return visual;
    }

    public ClothingItem getClothingItem() {
        String model = getClothingItemName();
        return OutfitManager.instance.clothingItem(model);
    }

    public String getClothingItemName() { return OutfitManager.instance.clothingModel(getFullType()); }

    public void applyClothingTint(ImmutableColor color) {
        setClothingAppearance(rgb(color), -2);
    }

    public void applyClothingTexture(int variant, boolean model) {
        ClothingItem asset = getClothingItem();
        validateTexture(asset, variant, model);
        setClothingAppearance(-2, variant);
    }

    private static void validateTexture(ClothingItem asset, int variant, boolean model) {
        if (asset == null || asset.hasModel() != model || variant < -1 || variant > 127 ||
                (variant >= 0 && variant >= (model ? asset.textureChoices.size() : asset.baseTextures.size())))
            throw new IllegalArgumentException("The garment does not have this texture variant");
    }

    public void applyClothingSnapshot(ItemVisual snapshot) {
        ClothingItem asset = getClothingItem();
        if (asset == null) throw new IllegalStateException("The saved garment requires its native wardrobe entry");
        boolean model = asset.hasModel();
        int variant = model ? snapshot.textureChoice : snapshot.baseTexture;
        validateTexture(asset, variant, model);
        setClothingAppearance(rgb(snapshot.getTint()), variant);
    }

    private void setClothingAppearance(int tint, int variant) {
        if (isDetached()) {
            if (tint != -2) stagedTint = tint;
            if (variant != -2) stagedTexture = variant;
        } else if (!NativeSurvivorEquipment.writeClothingAppearance(world, id, tint, variant)) {
            throw new IllegalStateException("Could not set the native garment appearance");
        }
    }

    public void applyOutfitVisual(ItemVisual outfit) {
        ClothingItem asset = getClothingItem();
        if (asset == null) return;
        var display = getVisual();
        if (outfit.getTint() != null) display.setTint(outfit.getTint());
        if (asset.hasModel()) {
            if (outfit.textureChoice >= 0) display.setTextureChoice(outfit.textureChoice);
        } else if (outfit.baseTexture >= 0) {
            display.setBaseTexture(outfit.baseTexture);
        }
    }

    private static int channel(float value) { return Math.round(Math.max(0f, Math.min(1f, value)) * 255f); }
    private static int rgb(ImmutableColor color) {
        return color == null ? -1 : (channel(color.r) << 16) | (channel(color.g) << 8) | channel(color.b);
    }

    public ItemBodyLocation canBeEquipped() { return getBodyLocation(); }

    public KahluaTable getModData() {
        if (!isDetached())
            return NativeLua.itemModData(world, id);
        if (detachedData == null)
            detachedData = NativeLua.newTable();
        return detachedData;
    }

    public boolean hasModData() {
        return isDetached() ? detachedData != null && !detachedData.isEmpty() : NativeLua.hasItemModData(world, id);
    }

    public int getCondition() {
        if (isDetached())
            return detachedCondition == null ? getConditionMax() : detachedCondition;
        return requireCondition(NativeSurvivorEquipment.getCondition(world, id, false));
    }

    public int getConditionMax() {
        return requireCondition(isDetached() ? NativeSurvivorEquipment.definitionCondition(detachedType) :
                NativeSurvivorEquipment.getCondition(world, id, true));
    }

    public void setCondition(int value) { setCondition(value, true); }

    public void setConditionNoSound(int value) { setCondition(value, false); }

    public void setCondition(int value, boolean playSound) {
        if (isDetached()) {
            detachedCondition = Math.max(0, Math.min(getConditionMax(), value));
        } else if (!NativeSurvivorEquipment.setCondition(world, id, value)) {
            throw new IllegalStateException("Could not change the native item's condition");
        }
    }

    public boolean isBroken() { return getConditionMax() > 0 && getCondition() == 0; }
    public boolean isFood() { return false; }
    public boolean IsFood() { return isFood(); }

    public float getAge() {
        float age = NativeTransactions.readItemAge(world, id);
        if (!Float.isFinite(age)) throw new IllegalStateException("Item age requires the current native item");
        return age;
    }

    public void setAge(float age) {
        if (!NativeTransactions.setItemAge(world, id, age))
            throw new IllegalStateException("Could not change the native item's age");
    }

    public boolean hasSharpness() { return Float.isFinite(NativeTransactions.readItemSharpness(world, id)); }

    public float getSharpness() {
        float sharpness = NativeTransactions.readItemSharpness(world, id);
        return Float.isFinite(sharpness) ? Math.min(sharpness, getMaxSharpness()) : 0f;
    }

    public float getMaxSharpness() {
        int maximum = getHeadConditionMax();
        return maximum > 0 ? getHeadCondition() / (float) maximum : 1f;
    }

    public void setSharpness(float sharpness) {
        if (hasSharpness() && !NativeTransactions.setItemSharpness(world, id, Math.min(sharpness, getMaxSharpness())))
            throw new IllegalStateException("Could not change the native item's sharpness");
    }

    public boolean hasHeadCondition() { return ItemHeadConditions.get(getFullType()) != null; }

    public int getHeadConditionMax() {
        var definition = ItemHeadConditions.get(getFullType());
        return definition == null ? 0 : headConditionMax(definition);
    }

    public int getHeadCondition() {
        var definition = ItemHeadConditions.get(getFullType());
        if (definition == null) return 0;
        Object stored = hasModData() ? getModData().rawget(HEAD_CONDITION) : null;
        int value = stored instanceof Number number ? number.intValue() : definition.initial();
        return Math.max(0, Math.min(value, headConditionMax(definition)));
    }

    public void setHeadCondition(int value) {
        var definition = ItemHeadConditions.get(getFullType());
        if (definition == null) return;
        value = Math.max(0, Math.min(value, headConditionMax(definition)));
        getModData().rawset(HEAD_CONDITION, (double)value);
    }

    private int headConditionMax(ItemHeadConditions.Definition definition) {
        return definition.maximum() < 0 ? getConditionMax() : definition.maximum();
    }

    public boolean isFavorite() { return isDetached() ? detachedFavorite : NativeSurvivorEquipment.isFavorite(world, id); }
    public boolean isEquipped() { return !isDetached() && NativeSurvivorEquipment.isEquipped(world, id); }

    public void setFavorite(boolean value) {
        if (isDetached()) detachedFavorite = value;
        else if (!NativeSurvivorEquipment.setFavorite(world, id, value))
            throw new IllegalStateException("Could not change the native item's favorite status");
    }

    private static int requireCondition(int value) {
        if (value < 0)
            throw new IllegalStateException("Item condition requires its current native definition");
        return value;
    }

    public float getWeight() {
        float weight = isDetached() ? NativeSurvivorEquipment.definitionWeight(detachedType) :
                NativeSurvivorEquipment.readItemWeight(world, id);
        if (!Float.isFinite(weight))
            throw new IllegalStateException("Item weight requires its current native inventory");
        return weight;
    }

    public float getActualWeight() { return getWeight(); }

    public String getType() {
        String type = getFullType();
        return type.substring(type.indexOf('.') + 1);
    }

    public String getModule() {
        String type = getFullType();
        int separator = type.indexOf('.');
        return separator < 0 ? "Base" : type.substring(0, separator);
    }

    public void save(ByteBuffer output, boolean net) {}

    public void load(ByteBuffer input, int worldVersion) {}

    public float worldXRotation;
    public float worldYRotation;
    public float worldZRotation;
    public java.lang.String getCategory() { return null; }
    public float getJobDelta() { return 0; }
    public int getKeyId() { return 0; }
    public float getLightStrength() { return 0; }
    public java.lang.String getName() { return null; }
    public java.lang.String getName(zombie.characters.IsoPlayer p0) { return null; }
    public zombie.inventory.ItemContainer getOutermostContainer() { return null; }
    public zombie.core.textures.Texture getTex() { return null; }
    public float getTorchDot() { return 0; }
    public float getUnequippedWeight() { return 0; }
    public java.lang.String getWorldStaticItem() { return null; }
    public boolean hasTag(zombie.scripting.objects.ItemTag p0) { return false; }
    public boolean isCanBandage() { return false; }
    public boolean isForceDropHeavyItem() { return false; }
    public boolean isHidden() { return false; }
    public boolean isRequiresEquippedBothHands() { return false; }
    public boolean isTorchCone() { return false; }
    public boolean isTwoHandWeapon() { return false; }
    public boolean isWaterSource() { return false; }
    public void updateAge() {  }
}
