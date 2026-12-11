package pzre.bridge;

/** Portals and movement of the fork-owned survivor body. */
public final class NativeTraversal {
    public static final int PRESENT = 1, OPEN = 2, SMASHED = 4, LOCKED = 8, PERMANENT = 16, BARRICADED = 32;
    public static final int FENCE = 1, WALL = 2, CLIMB_WINDOW = 3, OPEN_WINDOW = 4, CLOSE_WINDOW = 5;
    public static final int RUNNING = 0, SPRINTING = 1, IGNORE_MOVEMENT = 2, MOVING = 3, CROUCHING = 4;
    // Mirrors ActorStatusFlag in native/actor_status.hpp.
    public static final int AIMING = 1 << 0, AIM_AT_FLOOR = 1 << 1, ATTACK_STARTED = 1 << 2, ATTACKING = 1 << 3;
    public static final int DO_SHOVE = 1 << 4, SHOVE_ANIMATION = 1 << 5, RANGED_WEAPON_EMPTY = 1 << 6;
    public static final int FALLING = 1 << 7, BLOCK_MOVEMENT = 1 << 8, GETTING_UP = 1 << 9, KNOCKED_DOWN = 1 << 10;
    public static final int IGNORES_MOVEMENT = 1 << 11, IS_MOVING = 1 << 12, IS_RUNNING = 1 << 13;
    public static final int IS_SPRINTING = 1 << 14, IS_SNEAKING = 1 << 15, CLIMBING = 1 << 16, ON_FLOOR = 1 << 17;
    public static final int TIMED_ACTIONS = 1 << 18;

    private NativeTraversal() {}

    public static native int state(long world, long id);
    public static native int windowStatus(long world, int x, int y, int z, boolean north);
    public static native boolean canClimb(long world, long id, int x, int y, int z, boolean north);
    public static native boolean frameClimbable(long world, long id, int x, int y, int z, boolean north);
    public static native boolean queueFrame(long world, long id, int x, int y, int z, boolean north);
    public static native boolean hoppable(long world, int x, int y, int z, int dx, int dy);
    public static native boolean queueFence(long world, long id, int dx, int dy);
    public static native boolean queueWindow(long world, long id, int x, int y, int z, boolean north, boolean toggle);
    public static native void clearPending(long world, long id, int kind);
    public static native int doorStatus(long world, int x, int y, int z, boolean north);
    public static native boolean couldOpenDoor(long world, long id, int x, int y, int z, boolean north);
    public static native boolean toggleDoor(long world, long id, int x, int y, int z, boolean north);
    public static native int actorStatus(long world, long id);
    public static native boolean movementFlag(long world, long id, int flag);
    public static native void setMovementFlag(long world, long id, int flag, boolean value);
}
