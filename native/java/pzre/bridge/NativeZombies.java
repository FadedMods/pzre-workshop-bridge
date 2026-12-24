package pzre.bridge;

import java.lang.ref.ReferenceQueue;
import java.lang.ref.WeakReference;
import java.util.ArrayList;
import java.util.Collection;
import java.util.HashMap;
import java.util.List;
import se.krka.kahlua.vm.KahluaTable;
import zombie.characters.IsoGameCharacter;
import zombie.characters.IsoPlayer;
import zombie.characters.IsoZombie;
import zombie.inventory.types.HandWeapon;
import zombie.iso.IsoCell;
import zombie.iso.IsoDirections;
import zombie.iso.IsoGridSquare;
import zombie.iso.Vector2;

/** On-demand zombie view for one native world generation. */
public final class NativeZombies {
    private static final int WORDS_PER_ZOMBIE = 11;
    public static final int CRAWLING = 1, FAKE_DEAD = 1 << 1, KNOCKED_DOWN = 1 << 2;
    private static final int ON_FLOOR = 1 << 3;
    public static final int SKELETON = 1 << 4, REANIMATED_PLAYER = 1 << 5, WAS_FAKE_DEAD = 1 << 6;
    public static final int USING_WORN_ITEMS = 1 << 7, FEMALE = 1 << 8;
    private static final int NATIVE_FLOOR_STATE = 1 << 9;
    public static final int ATTACKING = 1 << 10;
    public static final int TARGETS_LOCAL_PLAYER = 1 << 11;
    public static final int FALL_ON_FRONT = 1 << 12;
    public static final int LUNGING = 1 << 13;

    public record Position(float x, float y, float z, boolean dead, float health) {}
    private record Tile(int x, int y, int z) {}

    private static final class ActorReference extends WeakReference<Actor> {
        private final int id;

        ActorReference(Actor actor, ReferenceQueue<Actor> expired) {
            super(actor, expired);
            this.id = actor.id;
        }
    }

    public static final class Actor {
        private final NativeZombies owner;
        private final int id;
        private final IsoZombie zombie;
        private Position last;
        private long stamp;
        private int flags;
        private int outfit;
        private int outfitSeed;
        private float facingX, facingY;

        private Actor(NativeZombies owner, int id, Position position, long stamp) {
            this.owner = owner;
            this.id = id;
            this.last = position;
            this.stamp = stamp;
            this.zombie = new IsoZombie(this);
        }

        public int id() {
            return id;
        }

        public boolean wasAliveInCompletedFrame() {
            synchronized (owner) {
                return stamp == owner.stamp && !last.dead();
            }
        }

        public Position position() {
            synchronized (owner) {
                // Preserve the last observed pose when this actor streams out or the world closes.
                owner.refresh();
                return last;
            }
        }

        public IsoCell cell() {
            synchronized (owner) {
                return owner.refresh() && stamp == owner.stamp ? owner.cell : null;
            }
        }

        public IsoGridSquare square() {
            synchronized (owner) {
                if (!owner.refresh() || stamp != owner.stamp)
                    return null;
                return owner.cell.getGridSquare((int) Math.floor(last.x()),
                    (int) Math.floor(last.y()), (int) Math.floor(last.z()));
            }
        }

        public boolean isOnFloor() {
            synchronized (owner) {
                if (!owner.refresh() || stamp != owner.stamp) return false;
                return (flags & NATIVE_FLOOR_STATE) != 0 ? (flags & ON_FLOOR) != 0 :
                        NativeWeapons.zombieOnFloor(owner.world, id, last.x, last.y);
            }
        }

        public boolean hasFlag(int state) {
            synchronized (owner) {
                owner.refresh();
                return (flags & state) != 0;
            }
        }

        public int outfitId() {
            synchronized (owner) {
                owner.refresh();
                return outfit;
            }
        }

        public int outfitSeed() {
            synchronized (owner) {
                owner.refresh();
                return outfitSeed;
            }
        }

        public IsoDirections direction() {
            synchronized (owner) {
                owner.refresh();
                return IsoDirections.fromAngle(facingX, facingY);
            }
        }

        public Vector2 facing() {
            synchronized (owner) {
                owner.refresh();
                return new Vector2(facingX, facingY);
            }
        }

        public void face(Vector2 direction) {
            float length = (float) Math.hypot(direction.x, direction.y);
            if (!Float.isFinite(length) || length <= 0f) return;
            synchronized (owner) {
                if (!owner.refresh() || stamp != owner.stamp || last.dead()) return;
                float x = direction.x / length;
                float y = direction.y / length;
                if (Math.abs(x - facingX) < 0.00001f && Math.abs(y - facingY) < 0.00001f) return;
                if (!NativeZombieSnapshot.facing(owner.world, id, x, y))
                    throw new IllegalStateException("The fork cannot turn this native zombie in the current scope");
                facingX = x;
                facingY = y;
            }
        }

        public void changeFall(boolean orientationOnly, boolean enabled) {
            synchronized (owner) {
                if (!owner.refresh() || stamp != owner.stamp || last.dead()) return;
                if (!NativeZombieSnapshot.fall(owner.world, id, orientationOnly, enabled))
                    throw new IllegalStateException("The fork cannot change this native zombie's fall in the current scope");
                owner.refresh();
            }
        }

        public float setCoordinate(int axis, float coordinate) {
            synchronized (owner) {
                requireCurrent();
                float x = axis == 0 ? coordinate : last.x();
                float y = axis == 1 ? coordinate : last.y();
                float z = axis == 2 ? coordinate : last.z();
                if ((x != last.x() || y != last.y() || z != last.z()) &&
                    !NativeZombieSnapshot.position(owner.world, id, x, y, z))
                    throw new IllegalStateException("Cannot move a native zombie outside its current tile");
                return coordinate;
            }
        }

        public void setHealth(float health) {
            synchronized (owner) {
                requireCurrent();
                if (health != last.health() && !NativeZombieSnapshot.health(owner.world, id, health))
                    throw new IllegalStateException("Cannot restore native zombie health");
            }
        }

        public void setOutfit(int outfit, int seed, boolean initialized) {
            synchronized (owner) {
                requireCurrent();
                if (this.outfit == outfit && outfitSeed == seed && initialized == (this.outfit != 0)) return;
                if (!NativeZombieSnapshot.outfit(owner.world, id, outfit, seed, initialized))
                    throw new IllegalStateException("Cannot restore native zombie outfit");
            }
        }

        public KahluaTable modData() {
            synchronized (owner) {
                requireCurrent();
                return NativeLua.zombieModData(owner.world, id);
            }
        }

        public void restoreModData(byte[] bytes) {
            synchronized (owner) {
                requireCurrent();
                NativeLua.restoreZombieModData(owner.world, id, bytes);
            }
        }

        public void restoreMembership() {
            synchronized (owner) {
                requireCurrent();
                if (!owner.published.contains(zombie)) owner.published.add(zombie);
            }
        }

        private void requireCurrent() {
            if (!owner.refresh() || stamp != owner.stamp)
                throw new IllegalStateException("The native zombie is no longer loaded");
        }

        public float hit(HandWeapon weapon, IsoGameCharacter attacker, float damage, boolean ignoreDamage,
                         float rangeFactor) {
            synchronized (owner) {
                var body = NativeSurvivorEquipment.owner(attacker);
                if (body == null || body.world() != owner.world || !owner.refresh() || stamp != owner.stamp ||
                        last.dead || weapon.getID() != 0 && !weapon.belongsToWorld(owner.world))
                    return 0.f;
                long result = NativeWeapons.hitZombie(owner.world, id, last.x, last.y, body.id(), weapon.getID(),
                        damage, rangeFactor, ignoreDamage, attacker.isCriticalHit(), 0);
                if (result == 0) return 0.f;
                float health = Float.intBitsToFloat((int) (result >>> 32));
                if (health <= 0f && !last.dead()) owner.pendingDeaths.add(new Death(zombie, attacker, weapon));
                last = new Position(last.x, last.y, last.z, health <= 0f, health);
                return Float.intBitsToFloat((int) result);
            }
        }
    }

    private final IsoCell cell;
    private final long world;
    private final HashMap<Integer, ActorReference> known = new HashMap<>();
    private final ReferenceQueue<Actor> expired = new ReferenceQueue<>();
    private final ArrayList<IsoZombie> published = new ArrayList<>();
    private final ArrayList<Death> pendingDeaths = new ArrayList<>();
    private List<IsoZombie> current = List.of();
    private HashMap<Tile, ArrayList<IsoZombie>> byTile;
    private long stamp;

    private record Death(IsoZombie zombie, IsoGameCharacter killer, HandWeapon weapon) {}

    public NativeZombies(IsoCell cell, long world) {
        this.cell = cell;
        this.world = world;
    }

    public synchronized ArrayList<IsoZombie> getZombieList() {
        return refresh() ? published : new ArrayList<>();
    }

    public synchronized void sampleCompletedFrame() { refresh(); }

    public void updateCompleted(int[] ids) {
        for (int id : ids) {
            IsoZombie zombie = byId(id);
            if (zombie != null && !zombie.isDead()) zombie.update();
        }
    }

    synchronized IsoZombie byId(int id) {
        if (!refresh()) return null;
        ActorReference reference = known.get(id);
        Actor actor = reference == null ? null : reference.get();
        return actor != null && actor.stamp == stamp ? actor.zombie : null;
    }

    public static boolean populationFactoryAvailable() {
        var cell = IsoCell.getInstance();
        return cell != null && NativeZombieSnapshot.factoryAvailable(cell.nativeZombies().world);
    }

    public static void dispatchPopulationDeaths() {
        var cell = IsoCell.getInstance();
        if (cell != null) cell.nativeZombies().dispatchDeaths();
    }

    private synchronized void dispatchDeaths() {
        if (!refresh() || pendingDeaths.isEmpty()) return;
        var deaths = List.copyOf(pendingDeaths);
        pendingDeaths.clear();
        for (Death death : deaths) death.zombie().onKilled(death.killer(), death.weapon(), true);
    }

    public synchronized IsoZombie materialize(IsoGridSquare square, IsoDirections direction, int outfit) {
        if (square == null || square.getCell() != cell || direction == null || !refresh()) return null;
        var facing = direction.ToVector();
        long handle = NativeZombieSnapshot.create(world, square.x + 0.5f, square.y + 0.5f, square.z,
            facing.x, facing.y);
        if (handle < 0) return null;
        int id = (int) handle;
        boolean materialized = false;
        try {
            if (!refresh()) throw new IllegalStateException("Cannot read the newly created native zombie");
            var reference = known.get(id);
            var actor = reference == null ? null : reference.get();
            if (actor == null || actor.stamp != stamp)
                throw new IllegalStateException("Native zombie creation did not publish its actor");
            if (outfit != 0) actor.zombie.setPersistentOutfitID(outfit, true);
            materialized = true;
            return actor.zombie;
        } finally {
            if (!materialized && !NativeZombieSnapshot.remove(world, id))
                throw new IllegalStateException("Could not retire a failed native zombie creation");
        }
    }

    public synchronized boolean detach(IsoZombie zombie) {
        if (zombie == null || zombie.getCell() != cell) return false;
        int id = (int) zombie.nativeId();
        if (!NativeZombieSnapshot.remove(world, id)) return false;
        NativeLua.forgetZombieModData(world, id);
        refresh();
        return true;
    }

    public synchronized boolean acceptsTarget(IsoPlayer player) {
        boolean hasObserver = false;
        for (IsoZombie zombie : current) {
            ActorReference reference = known.get((int) zombie.nativeId());
            Actor actor = reference == null ? null : reference.get();
            if (actor == null || actor.last.dead()) continue;
            hasObserver = true;
            if (zombie.permitsSpotting(player)) return true;
        }
        // The native sense record describes the candidate globally. Apply its Ghost bit when all observers veto.
        return !hasObserver;
    }

    public synchronized void addAt(int x, int y, int z, Collection<? super IsoZombie> destination) {
        if (!refresh()) return;
        if (byTile == null) {
            byTile = new HashMap<>();
            for (IsoZombie zombie : current) {
                Actor actor = known.get((int) zombie.nativeId()).get();
                if (actor == null) continue;
                Position here = actor.last;
                Tile tile = new Tile((int) Math.floor(here.x()), (int) Math.floor(here.y()), (int) Math.floor(here.z()));
                byTile.computeIfAbsent(tile, key -> new ArrayList<>()).add(zombie);
            }
        }
        var found = byTile.get(new Tile(x, y, z));
        if (found != null) destination.addAll(found);
    }

    public synchronized void retire() {
        current = List.of();
        published.clear();
        pendingDeaths.clear();
        byTile = null;
        known.clear();
        stamp = 0;
    }

    private boolean refresh() {
        if (IsoCell.getInstance() != cell)
            return false;
        final long next;
        try {
            next = NativeZombieSnapshot.stamp(world);
        } catch (UnsatisfiedLinkError ignored) {
            return false;
        }
        if (next == 0)
            return false;
        if (next == stamp)
            return true;

        final int[] rows = NativeZombieSnapshot.rows(world);
        if (rows == null || rows.length % WORDS_PER_ZOMBIE != 0)
            return false;

        ActorReference deadReference;
        while ((deadReference = (ActorReference) expired.poll()) != null)
            known.remove(deadReference.id, deadReference);

        var zombies = new ArrayList<IsoZombie>(rows.length / WORDS_PER_ZOMBIE);
        for (int offset = 0; offset < rows.length; offset += WORDS_PER_ZOMBIE) {
            final int id = rows[offset];
            final var position = new Position(Float.intBitsToFloat(rows[offset + 1]),
                Float.intBitsToFloat(rows[offset + 2]), Float.intBitsToFloat(rows[offset + 3]),
                rows[offset + 4] != 0, Float.intBitsToFloat(rows[offset + 5]));
            final var reference = known.get(id);
            Actor actor = reference == null ? null : reference.get();
            if (actor == null) {
                actor = new Actor(this, id, position, next);
                known.put(id, new ActorReference(actor, expired));
            } else {
                if (actor.stamp == stamp && !actor.last.dead() && position.dead() &&
                    NativeZombieSnapshot.factoryAvailable(world))
                    pendingDeaths.add(new Death(actor.zombie, null, null));
                actor.last = position;
                actor.stamp = next;
            }
            actor.flags = rows[offset + 6];
            actor.outfit = rows[offset + 7];
            actor.facingX = Float.intBitsToFloat(rows[offset + 8]);
            actor.facingY = Float.intBitsToFloat(rows[offset + 9]);
            actor.outfitSeed = rows[offset + 10];
            zombies.add(actor.zombie);
        }
        current = zombies;
        published.clear();
        published.addAll(zombies);
        byTile = null;
        stamp = next;
        return true;
    }
}
