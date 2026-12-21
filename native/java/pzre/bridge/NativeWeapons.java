package pzre.bridge;

import java.util.ArrayList;
import java.util.List;
import zombie.scripting.objects.AmmoType;
import zombie.scripting.objects.WeaponReloadType;

/** Weapon definitions and item state from the current fork world. */
public final class NativeWeapons {
    private static final int WEAPON = 1;
    private static final int RANGED = 2;
    private static final int AIMED = 4;
    private static final int CHAMBER = 8;
    private static final int RACK = 16;
    private static final int TWO_HANDS = 32;
    private static final int REQUIRES_BOTH_HANDS = 64;

    public static final int CHAMBERED = 1;
    public static final int SPENT_CHAMBERED = 2;
    public static final int JAMMED = 4;
    public static final int CONTAINS_CLIP = 8;
    public static final int PART_AIMING_TIME = 0;
    public static final int PART_HIT_CHANCE = 1;
    public static final int PART_RECOIL = 4;
    private static final String[] PART_SLOTS = {"Scope", "Clip", "Sling", "Canon", "Stock", "RecoilPad"};

    private NativeWeapons() {}

    public record Definition(int maxAmmo, int flags, float minDamage, float maxDamage, float minRange, float maxRange,
                             int maxHitCount, int conditionLowerChance, int doorDamage, int ammoPerShot,
                             int projectileCount, AmmoType ammoType, String magazineType, WeaponReloadType reloadType,
                             int soundRadius, int soundVolume, int kind, float criticalMultiplier, int recoilDelay,
                             int aimingTime, int hitChance, float aimingRangeModifier, int categories, int maxUses) {
        public boolean isWeapon() { return (flags & WEAPON) != 0; }
        public boolean isRanged() { return (flags & RANGED) != 0; }
        public boolean isAimed() { return (flags & AIMED) != 0; }
        public boolean hasChamber() { return (flags & CHAMBER) != 0; }
        public boolean rackAfterShot() { return (flags & RACK) != 0; }
        public boolean isTwoHanded() { return (flags & TWO_HANDS) != 0; }
        public boolean requiresBothHands() { return (flags & REQUIRES_BOTH_HANDS) != 0; }
    }

    public record PartDefinition(String slot, List<String> mountOn) {}

    public static int partSlot(String name) {
        for (int index = 0; index < PART_SLOTS.length; index++) {
            if (PART_SLOTS[index].equals(name)) return index;
        }
        return -1;
    }

    public static PartDefinition partDefinition(long world, int item, String detachedType) {
        if (item == 0) {
            var player = NativeActors.localPlayer();
            if (player == null) return null;
            world = player.world();
        }
        int[] data = readPart(world, item, detachedType);
        if (data == null) return null;
        var mounts = new ArrayList<String>(data.length - 1);
        for (int index = 1; index < data.length; index++) {
            String type = definitionType(world, data[index]);
            if (type != null) mounts.add(type);
        }
        String extra = NativeWeaponAccessories.additionalSlot(detachedType);
        return new PartDefinition(extra == null ? PART_SLOTS[data[0]] : extra, List.copyOf(mounts));
    }

    public static int[] installedParts(long world, int weapon) { return readParts(world, weapon); }
    public static String partType(long world, int definitionId) { return definitionType(world, definitionId); }

    public static Definition definition(long world, int item, String detachedType) {
        if (item == 0) {
            var player = NativeActors.localPlayer();
            if (player == null) return null;
            world = player.world();
        }
        int[] data = readDefinition(world, item, detachedType);
        if (data == null) return null;
        AmmoType ammoType = data[11] == 0 ? null : AmmoType.fromNativeItemKey(definitionType(world, data[11]));
        String magazineType = data[12] == 0 ? null : definitionType(world, data[12]);
        return new Definition(data[0], data[1], asFloat(data[2]), asFloat(data[3]), asFloat(data[4]), asFloat(data[5]),
                data[6], data[7], data[8], data[9], data[10], ammoType, magazineType == null ? "" : magazineType,
                WeaponReloadType.fromNativeCode(data[13]), data[14], data[15], data[16], asFloat(data[17]),
                data[18], data[19], data[20], asFloat(data[21]), data[22], data[23]);
    }

    public static String sound(long world, int item, String detachedType, boolean rack) {
        if (item != 0) return readWeaponSound(world, item, null, rack);
        var player = NativeActors.localPlayer();
        return player == null ? null : readWeaponSound(player.world(), 0, detachedType, rack);
    }

    private static float asFloat(int bits) { return Float.intBitsToFloat(bits); }
    public static native boolean hasNativeDefinitions();
    private static native int[] readDefinition(long world, int item, String detachedType);
    private static native int[] readPart(long world, int item, String detachedType);
    private static native int[] readParts(long world, int weapon);
    private static native String readWeaponSound(long world, int item, String detachedType, boolean rack);
    private static native String definitionType(long world, int definitionId);
    public static native int readAmmo(long world, int item);
    public static native boolean setAmmo(long world, int item, int count);
    public static native int readUses(long world, int item);
    public static native boolean setUses(long world, int item, int count);
    public static native int readGunFlags(long world, int item);
    public static native boolean setGunFlags(long world, int item, int mask, int value);
    public static native float readPartModifier(long world, int weapon, int stat);
    public static native long playActorSound(long world, long actor, String name);
    public static native boolean actorVoiceActive(long handle);
    public static native boolean attachPart(long world, long actor, int weapon, int part, String detachedType);
    public static native int detachPart(long world, long actor, int weapon, int slot);
    public static native boolean zombieOnFloor(long world, int zombie, float x, float y);
    static native long hitZombie(long world, int zombie, float x, float y, long attacker, int item,
                                 float damage, float rangeFactor, boolean ignoreDamage, boolean critical, int reaction);
}
