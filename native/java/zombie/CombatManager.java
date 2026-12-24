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

    public void attackCollisionCheck(zombie.characters.IsoGameCharacter p0, zombie.inventory.types.HandWeapon p1, zombie.ai.states.SwipeStatePlayer p2, zombie.AttackType p3) {  }
    public void calculateHitListWeapon(zombie.characters.IsoGameCharacter p0, zombie.network.fields.hit.AttackVars p1, java.util.List p2) {  }
    public void processBallisticsTargets(zombie.characters.IsoGameCharacter p0, zombie.inventory.types.HandWeapon p1, java.util.List p2) {  }
    public void calculateHitInfoList(zombie.characters.IsoGameCharacter p0) {  }
    public void missedShot(zombie.characters.IsoGameCharacter p0, float p1, float p2, float p3, float p4) {  }

    public static class HitChanceData {
        public HitChanceData() { }
    
        public float hitChance() { return 0; }
}

    public zombie.popman.ObjectPool hitInfoPool;
    public zombie.CombatManager.HitChanceData calculateHitChanceData(zombie.characters.IsoGameCharacter p0, zombie.inventory.types.HandWeapon p1, zombie.iso.IsoMovingObject p2, float p3) { return null; }
    public static boolean checkPVP(zombie.iso.IsoMovingObject p0, zombie.iso.IsoMovingObject p1, boolean p2) { return false; }
    public static zombie.CombatManager getInstance() { return instance; }
}
