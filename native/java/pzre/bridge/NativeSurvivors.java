package pzre.bridge;

import java.util.ArrayList;
import java.util.List;
import zombie.inventory.ItemContainer;

/** Independent human actors owned by the current single-player fork world. */
public final class NativeSurvivors {
    private NativeSurvivors() {}

    public record State(float x, float y, float z, float forwardX, float forwardY,
                        float health, float endurance, boolean active, boolean dead) {}

    /** The ID is durable within a save. Each load issues new live handles. */
    public static final class Actor {
        private final long world;
        private final long id;

        private Actor(long world, long id) {
            this.world = world;
            this.id = id;
        }

        public long id() { return id; }
        public long world() { return world; }

        public State state() {
            State current = stateOrNull();
            if (current == null) throw new IllegalStateException("Survivor handle is outside its active world or frame");
            return current;
        }

        public State stateOrNull() {
            float[] data = sample(world, id);
            return data == null ? null :
                    new State(data[0], data[1], data[2], data[3], data[4], data[5], data[6], data[7] != 0, data[8] != 0);
        }

        public boolean moveTo(float x, float y) { return NativeSurvivors.moveTo(world, id, x, y); }

        public boolean teleport(float x, float y, float z) { return NativeSurvivors.teleport(world, id, x, y, z); }

        public boolean face(float x, float y) { return NativeSurvivors.face(world, id, x, y); }

        public boolean setHealth(float value) { return NativeSurvivors.setHealth(world, id, value); }

        public boolean setEndurance(float value) { return NativeSurvivors.setEndurance(world, id, value); }

        public boolean setSceneCulled(boolean culled) { return NativeSurvivors.setSceneCulled(world, id, culled); }

        public boolean applyAppearance(boolean female, String hair, String beard, int skinIndex,
                                       String skinName, float[] hairRgb, float[] beardRgb) {
            return NativeSurvivors.applyAppearance(world, id, female, hair, beard, skinIndex,
                    skinName, hairRgb, beardRgb);
        }

        public ItemContainer inventory() {
            return NativeTransactions.container(world, NativeSurvivors.inventory(world, id));
        }

        public boolean remove() { return NativeSurvivors.remove(world, id); }

        public byte[] captureState() { return NativeSurvivors.captureState(world, id); }
        public boolean restoreState(byte[] state) { return NativeSurvivors.restoreState(world, id, state); }
        public byte[] captureEquipment() { return NativeSurvivors.captureEquipment(world, id); }
        public boolean restoreEquipment(byte[] equipment) {
            return NativeSurvivors.restoreEquipment(world, id, equipment);
        }
    }

    /** Spawn on a streamed ground tile. Call on the fork's simulation thread. */
    public static Actor spawn(float x, float y) {
        long world = currentWorld();
        long id = spawn(world, x, y);
        if (id == 0) throw new IllegalStateException("A native survivor requires a live single-player world and ground tile");
        return new Actor(world, id);
    }

    public static Actor spawn(float x, float y, float z) {
        long world = currentWorld();
        long id = spawn(world, x, y, z);
        if (id == 0) throw new IllegalStateException("A native survivor requires a live single-player world and loaded floor");
        return new Actor(world, id);
    }

    /** Resolves the durable ID in the current world's native actor registry. */
    public static Actor attach(long id) {
        long world = currentWorld();
        return world >= 0 && id > 0 && sample(world, id) != null ? new Actor(world, id) : null;
    }

    public static List<Actor> all() {
        long world = currentWorld();
        long[] ids = roster(world);
        if (ids == null) return List.of();
        var actors = new ArrayList<Actor>(ids.length);
        for (long id : ids) actors.add(new Actor(world, id));
        return List.copyOf(actors);
    }

    /** Number of verified native body-queue submissions in this process. */
    public static native long drawSubmissions();
    public static native boolean canChange(long world);

    private static native long currentWorld();
    private static native long spawn(long world, float x, float y);
    private static native long spawn(long world, float x, float y, float z);
    private static native long[] roster(long world);
    private static native float[] sample(long world, long id);
    private static native boolean moveTo(long world, long id, float x, float y);
    private static native boolean teleport(long world, long id, float x, float y, float z);
    private static native boolean face(long world, long id, float x, float y);
    private static native boolean setHealth(long world, long id, float value);
    private static native boolean setEndurance(long world, long id, float value);
    private static native boolean setSceneCulled(long world, long id, boolean culled);
    private static native boolean applyAppearance(long world, long id, boolean female,
                                                  String hair, String beard, int skinIndex,
                                                  String skinName, float[] hairRgb, float[] beardRgb);
    private static native int inventory(long world, long id);
    private static native boolean remove(long world, long id);
    private static native byte[] captureState(long world, long id);
    private static native boolean restoreState(long world, long id, byte[] state);
    private static native byte[] captureEquipment(long world, long id);
    private static native boolean restoreEquipment(long world, long id, byte[] equipment);
}
