package zombie;

import zombie.characters.IsoGameCharacter;
import zombie.characters.IsoLivingCharacter;
import zombie.characters.IsoPlayer;
import zombie.inventory.types.HandWeapon;
import zombie.iso.IsoGridSquare;
import zombie.iso.IsoMovingObject;
import zombie.network.fields.hit.HitInfo;

/** The stock attack entry mounted-animal combat mods inject. */
public final class CombatManager {
    public static final CombatManager instance = new CombatManager();

    private CombatManager() {}

    public void pressedAttack(IsoPlayer player) {}

    public HitInfo calcValidTarget(IsoLivingCharacter attacker, HandWeapon weapon, IsoMovingObject target, float range) {
        return target == null ? null : new HitInfo(target);
    }

    public boolean removeTargetObjects(IsoMovingObject target, IsoGameCharacter attacker, boolean force) {
        return false;
    }

    public void fireWeapon(HandWeapon weapon, IsoGameCharacter wielder) {}

    public static final class HitData {}

    public float getDamage(IsoGameCharacter target, HandWeapon weapon, HitData hit) { return 0f; }

    public void addTracerEffect(IsoGameCharacter wielder, float x, float y, float z, float range, IsoGridSquare square) {}

    public void addTracerEffect(IsoGameCharacter wielder, float range) {}
}
