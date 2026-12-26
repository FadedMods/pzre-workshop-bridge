package zombie.iso;

import java.lang.ref.ReferenceQueue;
import java.lang.ref.WeakReference;
import java.util.AbstractSet;
import java.util.Collections;
import java.util.ArrayList;
import java.util.HashMap;
import java.util.Iterator;
import java.util.LinkedHashSet;
import java.util.Set;
import pzre.bridge.NativeActors;
import pzre.bridge.FpeVulkanBridge;
import pzre.bridge.NativeSurvivors;
import pzre.bridge.NativeZombies;
import zombie.characters.IsoSurvivor;
import zombie.vehicles.BaseVehicle;
import zombie.characters.IsoPlayer;
import zombie.characters.IsoZombie;
import zombie.iso.areas.IsoBuilding;
import zombie.iso.areas.IsoRoom;
import zombie.iso.sprite.IsoSprite;

/** Bridge-owned cell handle for the native world's town rendering stage. */
public final class IsoCell {
    private static volatile IsoCell current;

    private record Coordinates(int x, int y, int z) {}
    private record ChunkCoordinates(int x, int y) {}

    private static final class SquareReference extends WeakReference<IsoGridSquare> {
        private final Coordinates coordinates;

        SquareReference(Coordinates coordinates, IsoGridSquare square, ReferenceQueue<IsoGridSquare> expired) {
            super(square, expired);
            this.coordinates = coordinates;
        }
    }

    private final long world;
    private final IsoWorld owner;
    private final NativeZombies zombies;
    private final Set<IsoMovingObject> actors = new LivingActors(true, true);
    private final Set<IsoMovingObject> additions = new LivingActors(false, true);
    private final Set<IsoMovingObject> removals = new LivingActors(false, false);
    private final HashMap<Coordinates, SquareReference> squares = new HashMap<>();
    private final HashMap<Integer, IsoSprite> sprites = new HashMap<>();
    private final HashMap<ChunkCoordinates, WeakReference<IsoChunk>> chunks = new HashMap<>();
    private final HashMap<Integer, IsoRoom> rooms = new HashMap<>();
    private final HashMap<Integer, IsoBuilding> buildings = new HashMap<>();
    private final ReferenceQueue<IsoGridSquare> expiredSquares = new ReferenceQueue<>();
    private IsoMetaGrid metadata;
    private short chunkLoadId;
    private Thread renderThread;
    private long renderFrame;

    private IsoCell(long world, IsoWorld owner) {
        this.world = world;
        this.owner = owner;
        zombies = new NativeZombies(this, world);
    }

    public static IsoCell getInstance() {
        return current;
    }

    boolean belongsTo(long revision) {
        return current == this && world == revision;
    }

    synchronized IsoMetaGrid metadata() {
        if (current != this) return null;
        if (metadata == null) metadata = IsoMetaGrid.forWorld(world);
        return metadata;
    }

    long currentRenderFrame() {
        return current == this && Thread.currentThread() == renderThread ? renderFrame : 0;
    }

    public NativeZombies nativeZombies() { return zombies; }

    public ArrayList<IsoZombie> getZombieList() { return zombies.getZombieList(); }

    public void sampleZombies() { zombies.sampleCompletedFrame(); }

    public void updateCompletedZombies(int[] ids) { zombies.updateCompleted(ids); }

    public boolean acceptsZombieTarget(IsoPlayer player) { return zombies.acceptsTarget(player); }

    public ArrayList<IsoSurvivor> getSurvivorList() {
        return current == this ? IsoSurvivor.publishedSurvivors(this) : new ArrayList<>();
    }

    public Set<IsoMovingObject> getObjectList() { return actors; }
    public Set<IsoMovingObject> getAddList() { return additions; }
    public Set<IsoMovingObject> getRemoveList() { return removals; }
    public boolean isSafeToAdd() { return current == this && NativeSurvivors.canChange(world); }

    ArrayList<IsoMovingObject> movingAt(int x, int y, int z) {
        var result = new ArrayList<IsoMovingObject>();
        if (current != this) return result;
        var player = NativeActors.playerInstance();
        var state = NativeActors.localPlayer();
        if (player != null && state != null && at(state.x(), state.y(), state.z(), x, y, z)) result.add(player);
        zombies.addAt(x, y, z, result);
        for (IsoSurvivor survivor : getSurvivorList()) {
            var actor = survivor.nativeActor();
            if (actor == null) continue;
            var position = actor.state();
            if (at(position.x(), position.y(), position.z(), x, y, z)) result.add(survivor);
        }
        return result;
    }

    private static boolean at(float x, float y, float z, int tileX, int tileY, int tileZ) {
        return (int) Math.floor(x) == tileX && (int) Math.floor(y) == tileY && (int) Math.floor(z) == tileZ;
    }

    private final class LivingActors extends AbstractSet<IsoMovingObject> {
        private final boolean published;
        private final boolean addToWorld;

        LivingActors(boolean published, boolean addToWorld) {
            this.published = published;
            this.addToWorld = addToWorld;
        }

        private Set<IsoMovingObject> snapshot() {
            if (!published || current != IsoCell.this) return Set.of();
            var live = new LinkedHashSet<IsoMovingObject>();
            var player = NativeActors.playerInstance();
            if (player != null) live.add(player);
            live.addAll(getSurvivorList());
            live.addAll(getZombieList());
            return live;
        }

        @Override public Iterator<IsoMovingObject> iterator() {
            return java.util.Collections.unmodifiableSet(snapshot()).iterator();
        }

        @Override public int size() { return snapshot().size(); }
        @Override public boolean contains(Object value) { return snapshot().contains(value); }

        @Override public boolean add(IsoMovingObject value) {
            if (!(value instanceof IsoSurvivor actor))
                throw new UnsupportedOperationException("Native player and zombie membership belongs to the fork");
            return change(actor, addToWorld);
        }

        @Override public boolean remove(Object value) {
            return published && value instanceof IsoSurvivor actor && change(actor, false);
        }

        private boolean change(IsoSurvivor actor, boolean show) {
            if (actor.getCell() != IsoCell.this) return false;
            boolean before = actor.nativeActor() != null;
            if (show == before) return false;
            if (!isSafeToAdd()) throw new IllegalStateException("Survivor membership requires the active simulation frame");
            if (show) actor.addToWorld();
            else actor.removeFromWorld();
            return (actor.nativeActor() != null) != before;
        }
    }

    IsoSprite sprite(int id) {
        synchronized (sprites) {
            return sprites.computeIfAbsent(id, key -> new IsoSprite(world, key));
        }
    }

    IsoRoom room(int id) {
        if (current != this || id < 0) return null;
        return rooms.computeIfAbsent(id, key -> {
            String name = NativeTileSprites.roomName(world, key);
            if (name == null) return null;
            int building = NativeTileSprites.roomBuilding(world, key);
            return new IsoRoom(name, building < 0 ? null : buildings.computeIfAbsent(building, IsoBuilding::new));
        });
    }

    public synchronized IsoChunk getChunk(int x, int y) {
        if (current != this) return null;
        ChunkCoordinates key = new ChunkCoordinates(x, y);
        var cached = chunks.get(key);
        IsoChunk chunk = cached == null ? null : cached.get();
        long frame = currentRenderFrame();
        if (chunk != null && frame != 0 && chunk.checkedInFrame == frame) return chunk;

        long[] geometry = NativeTileSprites.chunkGeometry(world, x, y);
        if (geometry == null) {
            chunks.remove(key);
            return null;
        }
        if (chunk != null && chunk.sameGeometry(geometry)) {
            chunk.checkedInFrame = frame;
            return chunk;
        }

        chunk = new IsoChunk(world, x, y, geometry, ++chunkLoadId);
        chunk.checkedInFrame = frame;
        if (chunks.size() > 1024)
            chunks.values().removeIf(reference -> reference.get() == null);
        chunks.put(key, new WeakReference<>(chunk));
        return chunk;
    }

    public IsoGridSquare getGridSquare(double x, double y, double z) {
        return getGridSquare((int) Math.floor(x), (int) Math.floor(y), (int) Math.floor(z));
    }

    public IsoChunk getChunkForGridSquare(int x, int y, int z) {
        return x < 0 || y < 0 ? null : getChunk(x / IsoChunk.SIZE, y / IsoChunk.SIZE);
    }

    public IsoGridSquare getGridSquare(Double x, Double y, Double z) {
        return getGridSquare(x.doubleValue(), y.doubleValue(), z.doubleValue());
    }

    public IsoGridSquare getGridSquare(int x, int y, int z) {
        if (current != this)
            return null;
        Coordinates coordinates = new Coordinates(x, y, z);
        synchronized (squares) {
            SquareReference expired;
            while ((expired = (SquareReference) expiredSquares.poll()) != null)
                squares.remove(expired.coordinates, expired);
            SquareReference reference = squares.get(coordinates);
            IsoGridSquare cached = reference == null ? null : reference.get();
            if (cached != null)
                return cached.isCurrentWorld() ? cached : null;
            IsoGridSquare square = IsoGridSquare.at(world, x, y, z);
            if (square != null)
                squares.put(coordinates, new SquareReference(coordinates, square, expiredSquares));
            return square;
        }
    }

    public void render() {
        if (current != this)
            throw new IllegalStateException("IsoCell belongs to a closed native world");
        if (Thread.currentThread() == renderThread)
            drawNative(world);
    }

    public static void enterWorld(long world) {
        IsoCell cell = current;
        IsoWorld owner = IsoWorld.instance;
        if (cell == null || cell.world != world || cell.owner != owner) {
            if (cell != null) {
                cell.release();
            }
            cell = new IsoCell(world, owner);
            owner.currentCell = cell;
            current = cell;
        }
    }

    private static void dispatch(long world) {
        enterWorld(world);
        IsoCell cell = current;
        cell.renderFrame++;
        cell.renderThread = Thread.currentThread();
        FpeVulkanBridge.beginFrame(world);
        try {
            NativeActors.syncRenderCamera(world);
            IsoWorld.instance.render();
            FpeVulkanBridge.captureCpuScenery(cell);
        } finally {
            try {
                FpeVulkanBridge.endFrame();
            } finally {
                cell.renderThread = null;
            }
        }
    }

    public Set<BaseVehicle> getVehicles() { return Collections.emptySet(); }

    public static void retire() {
        IsoCamera.frameState.camCharacter = null;
        IsoCell cell = current;
        current = null;
        if (cell != null) cell.release();
    }

    private void release() {
        zombies.retire();
        var previousSquares = new ArrayList<IsoGridSquare>();
        synchronized (squares) {
            for (var reference : squares.values()) {
                var square = reference.get();
                if (square != null) previousSquares.add(square);
            }
            squares.clear();
        }
        for (var square : previousSquares) square.releaseTileObjects();
        if (owner.currentCell == this) owner.currentCell = null;
        FpeVulkanBridge.retire(world);
    }

    private static native void drawNative(long world);

    public void ProcessRemoveItems(java.util.Iterator p0) {  }
    public void update() {  }

    public zombie.iso.IsoChunkMap[] chunkMap = new IsoChunkMap[] {
        new IsoChunkMap(), new IsoChunkMap(), new IsoChunkMap(), new IsoChunkMap()
    };
    public java.util.ArrayList roomLights = new java.util.ArrayList();
    public zombie.iso.IsoChunkMap getChunkMap(int p0) {
        return chunkMap[Math.max(0, Math.min(chunkMap.length - 1, p0))];
    }
    public se.krka.kahlua.vm.KahluaTable getDrag(int p0) { return null; }
    public java.util.Stack getLamppostPositions() { return new java.util.Stack(); }
    public int getSnowTarget() { return 0; }
    public java.util.ArrayList getStaticUpdaterObjectList() { return new java.util.ArrayList(); }
    public boolean gridSquareIsSnow(int p0, int p1, int p2) { return false; }

    public static class PerPlayerRender {
        public int minX, minY, maxX, maxY;
    }
}
