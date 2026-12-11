package zombie.inventory.types;

import java.util.List;
import pzre.bridge.NativeWeaponAccessories;
import pzre.bridge.NativeWeapons;
import se.krka.kahlua.vm.KahluaTable;
import zombie.inventory.InventoryItem;
import zombie.inventory.ItemContainer;

/** An inventory part or the same part mounted in a native firearm slot. */
public class WeaponPart extends InventoryItem {
    private static final String CHARGE_INITIALIZED = "PZRE.GunLightCharge";
    private static final float GUN_LIGHT_USE_DELTA = 0.001f;
    private static final int FULL_CHARGE = Math.round(1f / GUN_LIGHT_USE_DELTA);

    private HandWeapon weapon;
    private String mountedType;
    private int slot;
    private boolean physicalMount;
    private NativeWeapons.PartDefinition definition;
    private Integer stagedCharge;
    private boolean stagedActive;

    public WeaponPart(long world, int id) { super(world, id); }
    public WeaponPart(String fullType) { super(fullType); }

    public String getPartType() { return partDefinition().slot(); }
    public List<String> getMountOn() { return partDefinition().mountOn(); }

    public void setPartType(String type) {
        if (!getPartType().equals(type))
            throw new IllegalArgumentException("This accessory uses its native mounting definition");
    }

    @Override protected boolean isDetached() { return weapon == null && super.isDetached(); }
    @Override public int getID() { return weapon == null || physicalMount ? super.getID() : 0; }
    @Override public boolean belongsToWorld(long world) {
        return (weapon == null || physicalMount) && super.belongsToWorld(world);
    }
    @Override public String getFullType() { return weapon == null ? super.getFullType() : mountedType; }
    @Override public ItemContainer getContainer() { return weapon == null ? super.getContainer() : null; }
    @Override public KahluaTable getModData() {
        return weapon == null || physicalMount ? super.getModData() : weapon.partData(this, slot, true);
    }
    @Override public boolean hasModData() {
        if (weapon == null || physicalMount) return super.hasModData();
        KahluaTable data = weapon.partData(this, slot, false);
        return data != null && !data.isEmpty();
    }

    boolean isLoose() { return weapon == null; }
    boolean isPhysicalMount() { return physicalMount; }

    void mounted(HandWeapon weapon, int slot, String fullType) {
        mounted(weapon, slot, fullType, false);
    }

    void mounted(HandWeapon weapon, int slot, String fullType, boolean physical) {
        this.weapon = weapon;
        this.slot = slot;
        mountedType = fullType;
        physicalMount = physical;
    }

    void unmounted() {
        weapon = null;
        mountedType = null;
        physicalMount = false;
    }

    void detached(long world, int item) {
        bindExistingInventoryItem(world, item);
        unmounted();
    }

    private boolean isGunLight() { return NativeWeaponAccessories.GUN_LIGHT_TYPE.equals(getFullType()); }

    public boolean canEmitLight() {
        return isGunLight() && (isDetached() || NativeWeaponAccessories.readCharge(nativeWorld(), getID()) >= 0);
    }

    public boolean isActivated() {
        if (!isGunLight()) return false;
        return isDetached() ? stagedActive : NativeWeaponAccessories.lightActive(nativeWorld(), getID());
    }

    public void setActivatedRemote(boolean enabled) {
        if (!isGunLight()) return;
        if (isDetached()) {
            stagedActive = enabled && getCurrentUses() > 0;
        } else if (!NativeWeaponAccessories.setLightActive(nativeWorld(), getID(), enabled)) {
            throw new IllegalStateException("The gun light must belong to the current native world");
        }
    }

    @Override public int getMaxUses() {
        return isGunLight() ? (int) Math.floor(1f / GUN_LIGHT_USE_DELTA) : super.getMaxUses();
    }

    @Override public int getCurrentUses() {
        if (!isGunLight()) return super.getCurrentUses();
        if (isDetached()) return stagedCharge == null ? FULL_CHARGE : stagedCharge;
        int charge = NativeWeaponAccessories.readCharge(nativeWorld(), getID());
        if (charge < 0)
            throw new IllegalStateException("The gun light must belong to the current native world");
        return charge;
    }

    @Override public void setCurrentUses(int uses) {
        if (!isGunLight()) {
            super.setCurrentUses(uses);
            return;
        }
        int charge = Math.max(0, Math.min(FULL_CHARGE, uses));
        if (isDetached()) {
            stagedCharge = charge;
            if (charge == 0) stagedActive = false;
            return;
        }
        if (!NativeWeaponAccessories.writeCharge(nativeWorld(), getID(), charge))
            throw new IllegalStateException("Could not update the native gun light charge");
        if (!Boolean.TRUE.equals(getModData().rawget(CHARGE_INITIALIZED)))
            getModData().rawset(CHARGE_INITIALIZED, true);
    }

    public float getCurrentUsesFloat() {
        return isGunLight() ? getCurrentUses() * GUN_LIGHT_USE_DELTA : getCurrentUses();
    }

    public void setCurrentUsesFloat(float charge) {
        if (!isGunLight()) throw new UnsupportedOperationException("This weapon part has no battery");
        if (!Float.isFinite(charge)) throw new IllegalArgumentException("Battery charge must be finite");
        setCurrentUses(Math.round(Math.max(0f, Math.min(1f, charge)) / GUN_LIGHT_USE_DELTA));
    }

    void initializeMountedCharge() {
        if (isGunLight() && getCurrentUses() == 0 && !Boolean.TRUE.equals(getModData().rawget(CHARGE_INITIALIZED)))
            setCurrentUses(FULL_CHARGE);
    }

    @Override protected void applyDetachedWeaponState(long world, int id) {
        super.applyDetachedWeaponState(world, id);
        if (!isGunLight()) return;
        int charge = stagedCharge == null ? FULL_CHARGE : stagedCharge;
        getModData().rawset(CHARGE_INITIALIZED, true);
        if (!NativeWeaponAccessories.writeCharge(world, id, charge) ||
                stagedActive && !NativeWeaponAccessories.setLightActive(world, id, true))
            throw new IllegalStateException("Could not adopt the native gun light state");
    }

    @Override protected void clearDetachedWeaponState() {
        super.clearDetachedWeaponState();
        stagedCharge = null;
        stagedActive = false;
    }

    private NativeWeapons.PartDefinition partDefinition() {
        if (definition == null)
            definition = NativeWeapons.partDefinition(nativeWorld(), getID(), getFullType());
        if (definition == null)
            throw new IllegalStateException("The current fork has no definition for this weapon part");
        return definition;
    }
}
