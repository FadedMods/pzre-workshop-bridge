package zombie.characters.animals.behavior;

import zombie.characters.IsoZombie;
import zombie.characters.animals.IsoAnimal;

/** Per-animal behavior stepped with the bridge animal walk. */
public class BaseAnimalBehavior {
    public final IsoAnimal parent;
    public boolean blockMovement;
    private long nextThreatCheck;

    public BaseAnimalBehavior(IsoAnimal animal) { parent = animal; }

    public IsoAnimal getAnimal() { return parent; }

    public void setBlockMovement(boolean value) {
        parent.setBlockMovement(value);
        blockMovement = value;
    }

    /** Companion mods can take over these autonomous movement decisions. */
    public void update() {
        if (blockMovement || parent.heldBy != null || parent.luredBy != null) return;
        long now = System.nanoTime();
        if (nextThreatCheck != 0 && now - nextThreatCheck < 0) return;
        nextThreatCheck = now + 500_000_000L;
        fleeFromChr();
    }

    public void fleeFromChr() {
        var cell = parent.getCell();
        if (cell == null) return;
        float x = parent.getX(), y = parent.getY();
        int z = (int) Math.floor(parent.getZ());
        float nearest = 36f;
        IsoZombie threat = null;
        for (IsoZombie zombie : cell.getZombieList()) {
            if (zombie.isDead() || (int) Math.floor(zombie.getZ()) != z) continue;
            float distance = zombie.DistToSquared(x, y);
            if (distance < nearest) {
                nearest = distance;
                threat = zombie;
            }
        }
        parent.spottedChr = threat;
        if (threat == null || !parent.getAnimalDefinition().fleeZombies) return;

        double dx = x - threat.getX(), dy = y - threat.getY();
        double length = Math.hypot(dx, dy);
        if (length <= 0.001) return;
        int targetX = (int) Math.floor(x + dx * 6 / length);
        int targetY = (int) Math.floor(y + dy * 6 / length);
        var square = cell.getGridSquare(targetX, targetY, z);
        if (square == null || !square.isSolidFloor()) return;
        parent.setVariable("animalRunning", true);
        parent.pathToLocation(targetX, targetY, z);
    }
}
