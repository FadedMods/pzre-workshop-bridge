package zombie.inventory.types;

import pzre.bridge.NativeTransactions;
import zombie.inventory.InventoryItem;

/** A prepared or raw food item in the fork's live inventory registry. */
public class Food extends InventoryItem {
    private static final int COOKED = 1;
    private static final int BURNT = 2;
    private static final int ROTTEN = 4;
    private static final int FRESH = 8;

    public Food(long world, int id) { super(world, id); }

    @Override
    public boolean isFood() { return true; }

    public float getHungChange() {
        float hunger = NativeTransactions.readFoodHunger(nativeWorld(), getID());
        if (!Float.isFinite(hunger)) throw new IllegalStateException("Food hunger requires the current native food");
        return hunger;
    }

    public float getHungerChange() { return getHungChange(); }

    public void setHungChange(float hunger) {
        if (!NativeTransactions.setFoodHunger(nativeWorld(), getID(), hunger))
            throw new IllegalStateException("Could not change the native food's hunger value");
    }

    public boolean isCooked() { return hasQuality(COOKED); }
    public boolean isBurnt() { return hasQuality(BURNT); }
    public boolean isRotten() { return hasQuality(ROTTEN); }
    public boolean isFresh() { return hasQuality(FRESH); }
    public boolean isPoison() { return getPoisonPower() > 0; }

    public int getPoisonPower() {
        int power = NativeTransactions.readFoodPoison(nativeWorld(), getID());
        if (power < 0) throw new IllegalStateException("Food poison requires the current native food");
        return power;
    }

    public void setPoisonPower(int power) {
        if (!NativeTransactions.setFoodPoison(nativeWorld(), getID(), power))
            throw new IllegalStateException("Could not change the native food's poison power");
    }

    private boolean hasQuality(int flag) {
        int quality = NativeTransactions.readFoodQuality(nativeWorld(), getID());
        if (quality < 0) throw new IllegalStateException("Food quality requires the current native food");
        return (quality & flag) != 0;
    }

    public java.lang.String getHerbalistType() { return null; }
    public boolean isbDangerousUncooked() { return false; }
}
