package pzre.bridge;

import zombie.characters.IsoGameCharacter;
import zombie.inventory.types.HandWeapon;

/** Translates human combat into the fork's active Player records. */
public final class NativeHumanCombat {
    private NativeHumanCombat() {}

    public static float hit(IsoGameCharacter target, IsoGameCharacter attacker, HandWeapon weapon,
                            float damage, float range, boolean shove, boolean exact) {
        var victim = NativeSurvivorEquipment.owner(target);
        var striker = NativeSurvivorEquipment.owner(attacker);
        if (victim == null || striker == null || victim.world() != striker.world() ||
                weapon.getID() != 0 && !weapon.belongsToWorld(striker.world())) return Float.NaN;
        long result = hit(victim.world(), victim.id(), striker.id(), weapon.getID(), damage, range, shove, exact);
        return result == -1L ? Float.NaN : publish(victim, result);
    }

    public static void damage(IsoGameCharacter target, float amount) {
        var victim = NativeSurvivorEquipment.owner(target);
        if (victim == null) return;
        long result = damage(victim.world(), victim.id(), amount);
        if (result != -1L) publish(victim, result);
    }

    public static void changePart(IsoGameCharacter target, int index, float lost) {
        var victim = NativeSurvivorEquipment.owner(target);
        if (victim == null) return;
        long result = changePart(victim.world(), victim.id(), index, lost);
        if (result != -1L) publish(victim, result);
    }

    public static boolean ignoresDamage(IsoGameCharacter target) {
        var victim = NativeSurvivorEquipment.owner(target);
        return victim != null && ignoresDamage(victim.world(), victim.id());
    }

    private static float publish(NativeSurvivorEquipment.Owner victim, long result) {
        if (victim.id() == 0) {
            float health = Float.intBitsToFloat((int) (result >>> 32) & 0x7fff_ffff);
            NativeActors.updateLocalHealth(victim.world(), health, result < 0);
        }
        return Float.intBitsToFloat((int) result);
    }

    private static native long hit(long world, long target, long striker, int item, float damage,
                                   float range, boolean shove, boolean exact);
    private static native long damage(long world, long target, float amount);
    private static native long changePart(long world, long target, int index, float lost);
    private static native boolean ignoresDamage(long world, long target);
}
