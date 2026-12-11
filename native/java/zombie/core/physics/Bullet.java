package zombie.core.physics;

/** Stock physics entry points vehicle and ballistics mods inject. */
public final class Bullet {
    public static void onVehicleConstraintImpulse(int vehicle, int other, int constraint, float impulse) {}

    public static void updateBallisticsTargetSkeleton(int target, int bone, float[] pose) {}

    public static int setVehicleStatic(int vehicle, boolean fixed) { return 0; }
}
