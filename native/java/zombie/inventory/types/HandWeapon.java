package zombie.inventory.types;

import java.util.ArrayList;
import java.util.List;
import pzre.bridge.NativeLua;
import pzre.bridge.NativeSurvivorEquipment;
import pzre.bridge.NativeTransactions;
import pzre.bridge.NativeWeaponAccessories;
import pzre.bridge.NativeWeapons;
import se.krka.kahlua.vm.KahluaTable;
import zombie.characters.IsoGameCharacter;
import zombie.characters.skills.PerkFactory.Perks;
import zombie.inventory.InventoryItem;
import zombie.scripting.objects.WeaponReloadType;

/** A melee weapon or firearm backed by the fork's item and combat definitions. */
public class HandWeapon extends InventoryItem {
    private static final int AXE = 1;
    private static final int BLUNT = 2;
    private static final int SPEAR = 32;
    private int detachedGunMask;
    private int detachedGunFlags;
    private WeaponPart[] mountedParts;
    private int[] mountedDefinitions;

    public HandWeapon(long world, int id) { super(world, id); }
    public HandWeapon(String fullType) { super(fullType); }

    public boolean isRanged() { return weaponDefinition().isRanged(); }
    public boolean isAimedFirearm() { return weaponDefinition().isAimed(); }
    public boolean isMelee() { return !isRanged() && nativeWeaponKind() != 7; }
    public boolean isTwoHandWeapon() { return weaponDefinition().isTwoHanded(); }
    public boolean isRequiresEquippedBothHands() { return weaponDefinition().requiresBothHands(); }
    public boolean haveChamber() { return weaponDefinition().hasChamber(); }
    public boolean isRackAfterShoot() { return weaponDefinition().rackAfterShot(); }
    public String getMagazineType() { return weaponDefinition().magazineType(); }
    public WeaponReloadType getWeaponReloadType() { return weaponDefinition().reloadType(); }
    public int getAmmoPerShoot() { return weaponDefinition().ammoPerShot(); }
    public int getProjectileCount() { return weaponDefinition().projectileCount(); }
    public float getMinDamage() { return weaponDefinition().minDamage(); }
    public float getMaxDamage() { return weaponDefinition().maxDamage(); }
    public float getMinRange() { return weaponDefinition().minRange(); }
    public float getMaxRange() { return weaponDefinition().maxRange(); }
    public float getMaxRange(IsoGameCharacter character) {
        return isRanged() ? getMaxRange() + weaponDefinition().aimingRangeModifier() *
                (character.getPerkLevel(Perks.Aiming) / 2.f) : getMaxRange();
    }
    public int getMaxHitCount() { return weaponDefinition().maxHitCount(); }
    public int getConditionLowerChance() { return weaponDefinition().conditionLowerChance(); }
    public int getDoorDamage() { return weaponDefinition().doorDamage(); }
    public int getSoundRadius() { return weaponDefinition().soundRadius(); }
    public int getSoundVolume() { return weaponDefinition().soundVolume(); }
    public int getAimingTime() {
        return Math.max(0, weaponDefinition().aimingTime() + partModifier(NativeWeapons.PART_AIMING_TIME));
    }
    public int getHitChance() {
        return Math.max(0, weaponDefinition().hitChance() + partModifier(NativeWeapons.PART_HIT_CHANCE));
    }
    public int getRecoilDelay() {
        return Math.max(0, weaponDefinition().recoilDelay() + partModifier(NativeWeapons.PART_RECOIL));
    }
    public int getRecoilDelay(IsoGameCharacter character) {
        float aiming = 1.f - character.getPerkLevel(Perks.Aiming) / 40.f;
        float strength = 1.f - (character.getPerkLevel(Perks.Strength) * 2.f - 10.f) / 40.f;
        InventoryItem other = character.getSecondaryHandItem();
        float occupiedHand = character.getPrimaryHandItem() == this && other != null && other != this ? 1.3f : 1.f;
        return Math.max(0, (int) (getRecoilDelay() * aiming * strength * occupiedHand));
    }

    public String getSwingSound() {
        return NativeWeapons.sound(nativeWorld(), getID(), isDetached() ? getFullType() : null, false);
    }

    public String getRackSound() {
        return NativeWeapons.sound(nativeWorld(), getID(), isDetached() ? getFullType() : null, true);
    }

    public String getSwingAnim() {
        return switch (WeaponType.getWeaponType(this)) {
            case UNARMED -> "Shove";
            case KNIFE -> "Stab";
            case HEAVY, CHAINSAW -> "Heavy";
            case SPEAR -> "Spear";
            case THROWING -> "Throw";
            case HANDGUN -> "Handgun";
            case FIREARM -> "Rifle";
            default -> "Bat";
        };
    }

    public float getDamageMod(IsoGameCharacter character) {
        int level = categoryPerk(character, 3);
        return level >= 7 ? 1.2f : level >= 3 ? 1.1f : 1.f;
    }

    public float getRangeMod(IsoGameCharacter character) {
        return categoryPerk(character, 7) >= 7 ? 1.2f : 1.f;
    }

    private int categoryPerk(IsoGameCharacter character, int minimum) {
        int categories = weaponDefinition().categories();
        if ((categories & BLUNT) != 0) {
            int level = character.getPerkLevel(Perks.Blunt);
            if (level >= minimum) return level;
        }
        if ((categories & AXE) != 0) {
            int level = character.getPerkLevel(Perks.Axe);
            if (level >= minimum) return level;
        }
        return (categories & SPEAR) == 0 ? 0 : character.getPerkLevel(Perks.Spear);
    }

    public int nativeWeaponKind() { return weaponDefinition().kind(); }

    private int partModifier(int stat) {
        return getID() != 0 && isRanged() ? Math.round(NativeWeapons.readPartModifier(nativeWorld(), getID(), stat)) : 0;
    }

    public WeaponPart getWeaponPart(String name) {
        int extra = NativeWeaponAccessories.slot(name);
        if (extra >= 0) return accessory(extra);
        int slot = NativeWeapons.partSlot(name);
        if (slot < 0) return null;
        refreshParts();
        return mountedParts == null ? null : mountedParts[slot];
    }

    public List<WeaponPart> getAllWeaponParts() {
        refreshParts();
        var parts = new ArrayList<WeaponPart>();
        if (mountedParts != null) {
            for (WeaponPart part : mountedParts) {
                if (part != null) parts.add(part);
            }
        }
        WeaponPart suppressor = accessory(NativeWeaponAccessories.SUPPRESSOR_SLOT);
        WeaponPart light = accessory(NativeWeaponAccessories.LIGHT_SLOT);
        if (suppressor != null) parts.add(suppressor);
        if (light != null) parts.add(light);
        return parts;
    }

    public WeaponPart getActiveLight() { return accessory(NativeWeaponAccessories.LIGHT_SLOT); }

    public WeaponPart getWeaponPart(WeaponPart part) {
        return part == null ? null : getWeaponPart(part.getPartType());
    }

    private IsoGameCharacter localOwner() {
        if (isDetached()) return null;
        var inventory = getContainer();
        var local = zombie.characters.IsoPlayer.getInstance();
        return inventory != null && inventory.isInCharacterInventory(local) ? local : null;
    }

    public void attachWeaponPart(WeaponPart part) { attachWeaponPart(part, true); }
    public void attachWeaponPart(WeaponPart part, boolean doChange) {
        attachWeaponPart(localOwner(), part, doChange);
    }
    public void attachWeaponPart(IsoGameCharacter character, WeaponPart part) {
        attachWeaponPart(character, part, true);
    }
    public void detachWeaponPart(WeaponPart part) { detachWeaponPart(localOwner(), part, true); }
    public void detachWeaponPart(String slot) { detachWeaponPart(getWeaponPart(slot)); }
    public void detachWeaponPart(IsoGameCharacter character, WeaponPart part) {
        detachWeaponPart(character, part, true);
    }

    public boolean isActivated() {
        WeaponPart light = getActiveLight();
        return light != null && light.isActivated();
    }

    public void setActivated(boolean enabled) {
        WeaponPart light = getActiveLight();
        if (light != null) light.setActivatedRemote(enabled);
    }

    private WeaponPart accessory(int slot) {
        if (getID() == 0 || !isRanged()) return null;
        long world = nativeWorld();
        int id = NativeWeaponAccessories.mounted(world, getID(), slot);
        if (!(NativeTransactions.item(world, id) instanceof WeaponPart part)) return null;
        part.mounted(this, slot, part.getFullType(), true);
        return part;
    }

    public void attachWeaponPart(IsoGameCharacter character, WeaponPart part, boolean doChange) {
        var owner = NativeSurvivorEquipment.owner(character);
        if (owner == null || !belongsToWorld(owner.world()) || part == null || !part.isLoose()) return;
        int oldId = part.getID();
        if (oldId != 0 && !part.belongsToWorld(owner.world())) return;
        String type = part.getFullType();
        String slotName = part.getPartType();
        int extra = NativeWeaponAccessories.slot(slotName);
        if (extra >= 0) {
            if (accessory(extra) != null || !part.getMountOn().contains(getFullType())) return;
            int container = NativeWeaponAccessories.socket(owner.world(), owner.id(), getID(), type);
            var mount = NativeTransactions.container(owner.world(), container);
            if (mount != null && mount.AddItem(part) == part) {
                part.initializeMountedCharge();
                part.mounted(this, extra, type, true);
            }
            return;
        }
        int slot = NativeWeapons.partSlot(slotName);
        if (slot < 0 || getWeaponPart(slotName) != null) return;
        KahluaTable weaponData = getModData();
        String key = partKey(slot);
        Object prior = weaponData.rawget(key);
        if (part.hasModData()) weaponData.rawset(key, partEntry(type, part.getModData()));
        else weaponData.rawset(key, null);
        if (!NativeWeapons.attachPart(owner.world(), owner.id(), getID(), oldId, oldId == 0 ? type : null)) {
            weaponData.rawset(key, prior);
            return;
        }
        if (oldId != 0) NativeTransactions.forgetItem(owner.world(), oldId, part);
        refreshParts();
        if (mountedParts == null || mountedParts[slot] == null) return;
        part.mounted(this, slot, type);
        mountedParts[slot] = part;
    }

    public void detachWeaponPart(IsoGameCharacter character, WeaponPart part, boolean doChange) {
        var owner = NativeSurvivorEquipment.owner(character);
        if (owner == null || !belongsToWorld(owner.world()) || part == null) return;
        String slotName = part.getPartType();
        if (part.isPhysicalMount()) {
            int extra = NativeWeaponAccessories.slot(slotName);
            if (extra < 0 || accessory(extra) != part) return;
            var inventory = character.getInventory();
            if (inventory != null && inventory.AddItem(part) == part) {
                part.setActivatedRemote(false);
                part.unmounted();
            }
            return;
        }
        int slot = NativeWeapons.partSlot(slotName);
        if (slot < 0 || getWeaponPart(slotName) != part) return;
        KahluaTable data = partData(part, slot, false);
        int id = NativeWeapons.detachPart(owner.world(), owner.id(), getID(), slot);
        if (id == 0) return;
        if (data != null) NativeLua.adoptItemModData(owner.world(), id, data);
        getModData().rawset(partKey(slot), null);
        if (NativeTransactions.adoptItem(owner.world(), id, part)) part.detached(owner.world(), id);
        mountedParts[slot] = null;
        mountedDefinitions[slot] = 0;
    }

    KahluaTable partData(WeaponPart part, int slot, boolean create) {
        refreshParts();
        if (mountedParts == null || mountedParts[slot] != part)
            throw new IllegalStateException("The native weapon part has left its mount");
        KahluaTable data = getModData();
        String key = partKey(slot);
        if (data.rawget(key) instanceof KahluaTable entry && part.getFullType().equals(entry.rawget("type")) &&
                entry.rawget("data") instanceof KahluaTable saved) return saved;
        if (!create) return null;
        KahluaTable table = NativeLua.newTable();
        data.rawset(key, partEntry(part.getFullType(), table));
        return table;
    }

    private static KahluaTable partEntry(String type, KahluaTable data) {
        KahluaTable entry = NativeLua.newTable();
        entry.rawset("type", type);
        entry.rawset("data", data);
        return entry;
    }

    private static String partKey(int slot) { return "PZRE.WeaponPart." + slot; }

    private void refreshParts() {
        if (getID() == 0 || !isRanged()) return;
        int[] definitions = NativeWeapons.installedParts(nativeWorld(), getID());
        if (definitions == null) {
            mountedParts = null;
            mountedDefinitions = null;
            return;
        }
        if (mountedParts == null) {
            mountedParts = new WeaponPart[definitions.length];
            mountedDefinitions = new int[definitions.length];
        }
        for (int slot = 0; slot < definitions.length; slot++) {
            int definition = definitions[slot];
            if (definition == mountedDefinitions[slot]) continue;
            if (definition == 0) {
                mountedParts[slot] = null;
            } else {
                String type = NativeWeapons.partType(nativeWorld(), definition);
                if (type == null) continue;
                WeaponPart part = new WeaponPart(type);
                part.mounted(this, slot, type);
                mountedParts[slot] = part;
            }
            mountedDefinitions[slot] = definition;
        }
    }

    public boolean isRoundChambered() { return flag(NativeWeapons.CHAMBERED); }
    public void setRoundChambered(boolean value) {
        if (isRanged()) setFlag(NativeWeapons.CHAMBERED, value && haveChamber());
    }
    public boolean isSpentRoundChambered() { return flag(NativeWeapons.SPENT_CHAMBERED); }
    public void setSpentRoundChambered(boolean value) { setFlag(NativeWeapons.SPENT_CHAMBERED, value); }
    public boolean isContainsClip() { return flag(NativeWeapons.CONTAINS_CLIP); }
    public void setContainsClip(boolean value) { setFlag(NativeWeapons.CONTAINS_CLIP, value); }
    public boolean isJammed() { return flag(NativeWeapons.JAMMED); }
    public void setJammed(boolean value) { setFlag(NativeWeapons.JAMMED, value); }

    @Override protected void applyDetachedWeaponState(long world, int id) {
        super.applyDetachedWeaponState(world, id);
        if (detachedGunMask != 0 && !NativeWeapons.setGunFlags(world, id, detachedGunMask, detachedGunFlags))
            throw new IllegalStateException("Could not adopt native firearm state");
    }

    @Override protected void clearDetachedWeaponState() {
        super.clearDetachedWeaponState();
        detachedGunMask = 0;
        detachedGunFlags = 0;
    }

    private boolean flag(int mask) {
        int flags = isDetached() ? detachedGunFlags : NativeWeapons.readGunFlags(nativeWorld(), getID());
        if (flags < 0) throw new IllegalStateException("Firearm requires its current native item");
        return (flags & mask) != 0;
    }

    private void setFlag(int mask, boolean value) {
        int bits = value ? mask : 0;
        if (isDetached()) {
            var definition = weaponDefinition();
            boolean chamberFlag = (mask & (NativeWeapons.CHAMBERED | NativeWeapons.SPENT_CHAMBERED)) != 0;
            if (!definition.isRanged() || value && (mask == NativeWeapons.CONTAINS_CLIP && getMagazineType().isEmpty() ||
                    chamberFlag && !definition.hasChamber()))
                throw new IllegalArgumentException("The native definition does not support this firearm state");
            detachedGunMask |= mask;
            detachedGunFlags = (detachedGunFlags & ~mask) | bits;
        } else if (!NativeWeapons.setGunFlags(nativeWorld(), getID(), mask, bits)) {
            throw new IllegalStateException("Could not change the native firearm state");
        }
    }

    public java.lang.String getFireMode() { return null; }
    public float getMaxSightRange(zombie.characters.IsoGameCharacter p0) { return 0; }
    public float getMinSightRange(zombie.characters.IsoGameCharacter p0) { return 0; }
    public float getProjectileSpread() { return 0; }
    public float getProjectileWeightCenter() { return 0; }
    public boolean isPiercingBullets() { return false; }
    public boolean isRangeFalloff() { return false; }
}
