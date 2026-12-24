package zombie.iso;

import java.util.ArrayDeque;
import java.util.ArrayList;
import java.util.Arrays;
import java.util.HashMap;
import java.util.List;
import pzre.bridge.NativeCraftRecipes;
import pzre.bridge.NativeLua;
import pzre.bridge.NativeTransactions;
import pzre.bridge.NativeTraversal;
import se.krka.kahlua.vm.KahluaTable;
import zombie.inventory.ItemContainer;
import zombie.iso.SpriteDetails.IsoFlagType;
import zombie.iso.areas.IsoBuilding;
import zombie.iso.areas.IsoRoom;
import zombie.iso.objects.IsoWorldInventoryObject;
import zombie.iso.objects.IsoDoor;
import zombie.iso.objects.IsoGenerator;
import zombie.iso.objects.IsoThumpable;
import zombie.iso.objects.IsoWindow;
import zombie.iso.objects.IsoWindowFrame;
import zombie.iso.sprite.IsoSprite;

/** Coordinates and world generation for a fork-owned square. */
public final class IsoGridSquare {
    private final long world;
    public final int x;
    public final int y;
    public final int z;
    private final IsoObject terrain;
    private int[] spriteStack;
    private List<IsoObject> tileObjects = List.of();
    private long spriteFrame;
    private long roomFrame;
    private int roomId;

    private IsoGridSquare(long world, int x, int y, int z) {
        this.world = world;
        this.x = x;
        this.y = y;
        this.z = z;
        this.terrain = new IsoObject(this, null, true);
    }

    public static IsoGridSquare at(long world, int x, int y, int z) {
        return NativeFishing.hasSquare(world, x, y, z) ? new IsoGridSquare(world, x, y, z) : null;
    }

    public int getX() { return x; }
    public int getY() { return y; }
    public int getZ() { return z; }
    public long nativeWorldRevision() { return world; }

    public boolean canReachTo(IsoGridSquare other) {
        return other != null && other.world == world && other.z == z &&
                NativeCraftRecipes.canReach(world, x, y, other.x, other.y, z);
    }

    public IsoCell getCell() {
        IsoCell cell = IsoCell.getInstance();
        return cell != null && cell.belongsTo(world) ? cell : null;
    }

    public IsoGridSquare getAdjacentSquare(IsoDirections direction) {
        IsoCell cell = getCell();
        if (cell == null || direction == null)
            return null;
        Vector2 offset = direction.ToVector();
        return cell.getGridSquare(x + Math.round(offset.x), y + Math.round(offset.y), z);
    }

    public IsoChunk getChunk() {
        IsoCell cell = getCell();
        return cell == null ? null : cell.getChunkForGridSquare(x, y, z);
    }

    public ArrayList<IsoWorldInventoryObject> getWorldObjects() {
        return NativeTransactions.floorItems(world, this);
    }

    public ArrayList<IsoMovingObject> getMovingObjects() {
        IsoCell cell = getCell();
        return cell == null ? new ArrayList<>() : cell.movingAt(x, y, z);
    }

    public List<IsoObject> getObjects() {
        IsoCell cell = getCell();
        if (cell == null) return List.of();
        List<IsoObject> staticObjects = tileObjects(cell);
        ArrayList<IsoWorldInventoryObject> items = getWorldObjects();
        var objects = new ArrayList<IsoObject>(staticObjects.size() + items.size());
        objects.addAll(staticObjects);
        objects.addAll(items);
        return objects;
    }

    ItemContainer containerFor(IsoObject target) {
        IsoCell cell = getCell();
        IsoSprite sprite = target.getSprite();
        if (cell == null || sprite == null) return null;
        int occurrence = 0;
        for (IsoObject object : tileObjects(cell)) {
            if (object == target)
                return NativeTransactions.townContainer(world, this, sprite.getID(), occurrence);
            if (object.getSprite().getID() == sprite.getID()) occurrence++;
        }
        return null;
    }

    KahluaTable modDataFor(IsoObject target, boolean create) {
        var cell = getCell();
        var sprite = target.getSprite();
        if (cell == null || sprite == null) return null;
        int occurrence = 0;
        for (var object : tileObjects(cell)) {
            if (object == target)
                return NativeLua.tileObjectModData(world, x, y, z, sprite.getID(), occurrence, sprite.getName(), create);
            if (object.getSprite().getID() == sprite.getID()) occurrence++;
        }
        return null;
    }

    private synchronized List<IsoObject> tileObjects(IsoCell cell) {
        long frame = cell.currentRenderFrame();
        if (frame != 0 && spriteFrame == frame) return tileObjects;
        int[] live = NativeTileSprites.ids(world, x, y, z);
        if (live == null) {
            releaseTileObjects();
            return tileObjects;
        }
        spriteFrame = frame;
        if (Arrays.equals(live, spriteStack)) return tileObjects;
        var previous = new HashMap<Integer, ArrayDeque<IsoObject>>();
        for (IsoObject object : tileObjects)
            previous.computeIfAbsent(object.getSprite().getID(), key -> new ArrayDeque<>()).addLast(object);
        var updated = new ArrayList<IsoObject>(live.length);
        var arriving = new ArrayList<IsoThumpable>();
        for (int id : live) {
            var matches = previous.get(id);
            IsoObject existing = matches == null ? null : matches.pollFirst();
            if (existing == null) {
                existing = tileObject(cell.sprite(id));
                if (existing instanceof IsoThumpable thumpable) arriving.add(thumpable);
            }
            updated.add(existing);
        }
        spriteStack = live;
        tileObjects = updated;
        for (var retired : previous.values())
            for (var object : retired)
                if (object instanceof IsoThumpable thumpable) thumpable.removeFromWorld();
        for (var thumpable : arriving) thumpable.addToWorld();
        return tileObjects;
    }

    synchronized void releaseTileObjects() {
        var retired = tileObjects;
        tileObjects = List.of();
        spriteStack = null;
        spriteFrame = 0;
        for (var object : retired)
            if (object instanceof IsoThumpable thumpable) thumpable.removeFromWorld();
    }

    private IsoObject tileObject(IsoSprite sprite) {
        var generator = IsoGenerator.forTile(this, sprite);
        if (generator != null) return generator;
        var properties = sprite.getProperties();
        boolean doorN = properties.has(IsoFlagType.doorN);
        boolean doorW = properties.has(IsoFlagType.doorW);
        boolean windowN = properties.has(IsoFlagType.windowN);
        boolean windowW = properties.has(IsoFlagType.windowW);
        if (properties.has("IsThumpable")) {
            if (doorN || doorW || windowN || windowW)
                return new IsoThumpable(this, sprite, doorN || windowN, doorN || doorW);
            return new IsoThumpable(this, sprite);
        }
        if (doorN || doorW) return new IsoDoor(this, sprite, doorN);
        if (windowN || windowW) return new IsoWindow(this, sprite, windowN);
        boolean frameN = properties.has(IsoFlagType.WindowN) || properties.has("windowFN");
        if (frameN || properties.has(IsoFlagType.WindowW) || properties.has("windowFW"))
            return new IsoWindowFrame(this, sprite, frameN);
        return new IsoObject(this, sprite, false);
    }

    private IsoGridSquare edgeOwner(IsoGridSquare other) {
        if (other == null || other.world != world || other.z != z ||
                Math.abs(x - other.x) + Math.abs(y - other.y) != 1)
            return null;
        return x > other.x || y > other.y ? this : other;
    }

    private List<IsoObject> portals() {
        IsoCell cell = getCell();
        return cell == null ? List.of() : tileObjects(cell);
    }

    public IsoObject getDoorTo(IsoGridSquare other) {
        var owner = edgeOwner(other);
        return owner == null ? null : owner.doorOn(x == other.x);
    }

    private IsoObject doorOn(boolean north) {
        for (var object : portals()) {
            if (object instanceof IsoDoor door && door.isNorth() == north && door.isPresent()) return door;
            if (object instanceof IsoThumpable door && door.isNorth() == north && door.isDoor()) return door;
        }
        return null;
    }

    public IsoWindow getWindowTo(IsoGridSquare other) {
        var owner = edgeOwner(other);
        return owner == null ? null : owner.windowOn(x == other.x);
    }

    private IsoWindow windowOn(boolean north) {
        for (var object : portals())
            if (object instanceof IsoWindow window && window.isNorth() == north && window.isPresent()) return window;
        return null;
    }

    public IsoWindow getWindow() {
        for (var object : portals())
            if (object instanceof IsoWindow window && window.isPresent()) return window;
        return null;
    }

    public IsoObject getDoorOrWindow(boolean north) {
        IsoObject door = doorOn(north);
        if (door != null) return door;
        IsoWindow window = windowOn(north);
        return window != null ? window : thumpableWindowOn(north);
    }

    public IsoThumpable getWindowThumpableTo(IsoGridSquare other) {
        var owner = edgeOwner(other);
        return owner == null ? null : owner.thumpableWindowOn(x == other.x);
    }

    private IsoThumpable thumpableWindowOn(boolean north) {
        for (var object : portals())
            if (object instanceof IsoThumpable window && window.isNorth() == north && window.isWindow()) return window;
        return null;
    }

    public IsoWindowFrame getWindowFrameTo(IsoGridSquare other) {
        var owner = edgeOwner(other);
        if (owner == null) return null;
        for (var object : owner.portals())
            if (object instanceof IsoWindowFrame frame && frame.isNorth() == (x == other.x)) return frame;
        return null;
    }

    public boolean isHoppableTo(IsoGridSquare other) {
        return edgeOwner(other) != null && NativeTraversal.hoppable(world, x, y, z, other.x - x, other.y - y);
    }

    public boolean isSolid() { return has(IsoFlagType.solid); }
    public boolean isSolidTrans() { return has(IsoFlagType.solidtrans); }
    public boolean isWaterSquare() { return (floorFlags() & NativeFishing.WATER_FLOOR) != 0; }

    public boolean isFree(boolean includeMovingObjects) {
        return isCurrentWorld() && !isSolid() && !isSolidTrans() &&
            (!includeMovingObjects || getMovingObjects().isEmpty());
    }

    public boolean testCollideAdjacent(IsoMovingObject mover, int dx, int dy, int dz) {
        if (dz != 0 || dx < -1 || dx > 1 || dy < -1 || dy > 1) return true;
        if (dx == 0 && dy == 0) return !isCurrentWorld();
        return !NativeCraftRecipes.canReach(world, x, y, x + dx, y + dy, z);
    }

    public boolean isCurrentWorld() {
        return NativeFishing.hasSquare(world, x, y, z);
    }

    public boolean isCanSee(int player) {
        return NativeFishing.canSee(world, x, y, z, player);
    }

    public boolean isCouldSee(int player) {
        try {
            return isCanSee(player);
        } catch (UnsupportedOperationException unavailable) {
            return false;
        }
    }

    public IsoObject getFloor() {
        IsoCell cell = getCell();
        if (cell == null) return null;
        for (IsoObject object : tileObjects(cell)) {
            if (object.hasProperty(IsoFlagType.solidfloor))
                return object;
        }
        return floorFlags() != 0 ? terrain : null;
    }

    public boolean isOutside() {
        return roomId(getCell()) < 0;
    }

    public boolean has(IsoFlagType flag) {
        if (flag == IsoFlagType.exterior) return isOutside();
        if (flag == IsoFlagType.water) return (floorFlags() & NativeFishing.WATER_FLOOR) != 0;
        if (flag == IsoFlagType.solidfloor && (floorFlags() & NativeFishing.SOLID_FLOOR) != 0)
            return true;
        IsoCell cell = getCell();
        if (cell == null || flag == null) return false;
        for (IsoObject object : tileObjects(cell)) {
            if (object.hasProperty(flag))
                return true;
        }
        return false;
    }

    public IsoRoom getRoom() {
        IsoCell cell = getCell();
        return cell == null ? null : cell.room(roomId(cell));
    }

    private int roomId(IsoCell cell) {
        if (cell == null) return -1;
        long frame = cell.currentRenderFrame();
        if (frame == 0) return NativeTileSprites.room(world, x, y, z);
        if (roomFrame != frame) {
            roomId = NativeTileSprites.room(world, x, y, z);
            roomFrame = frame;
        }
        return roomId;
    }

    public IsoBuilding getBuilding() {
        IsoRoom room = getRoom();
        return room == null ? null : room.getBuilding();
    }

    public boolean HasStairs() {
        return NativeTileSprites.hasStairs(world, x, y, z);
    }

    public boolean HasStairsBelow() {
        return z > -32 && NativeTileSprites.hasStairs(world, x, y, z - 1);
    }

    public boolean TreatAsSolidFloor() {
        return isSolidFloor() || HasStairs();
    }

    public boolean isSolidFloor() { return (floorFlags() & NativeFishing.SOLID_FLOOR) != 0; }

    public float getApparentZ(float localX, float localY) {
        return NativeTileSprites.apparentZ(world, x, y, z, localX, localY);
    }

    public float getLightLevel(int player) {
        return NativeFishing.lightLevel(world, x, y, z, player);
    }

    int floorFlags() {
        return NativeFishing.floorFlags(world, x, y, z);
    }

    public void startWaterSplash(boolean bigSplash) {
        NativeFishing.startWaterSplash(world, x, y, z, bigSplash);
    }

    public static class ResultLight {
        public ResultLight() { }

        public int x;
        public int y;
        public int z;
        public float b;
        public int flags;
        public float g;
        public int id;
        public float r;
        public int radius;
    }

    public interface GetSquare {
        IsoGridSquare getGridSquare(int x, int y, int z);
    }

    public boolean isBlockedTo(zombie.iso.IsoGridSquare p0) { return false; }
    public boolean isBlockedTo(zombie.iso.IsoGridSquare p0, zombie.iso.IsoGridSquare.GetSquare p1) { return false; }

    public interface ILighting {
        boolean bCanSee();
        boolean bCouldSee();
        boolean bSeen();
        float darkMulti();
        ResultLight getResultLight(int index);
        zombie.core.textures.ColorInfo lightInfo();
        int lightverts(int index);
        int resultLightCount();
        float targetDarkMulti();
    }

    private static final zombie.core.textures.ColorInfo DEFAULT_LIGHT_INFO = new zombie.core.textures.ColorInfo(1f, 1f, 1f, 1f);
    private static final ILighting DEFAULT_LIGHTING = new ILighting() {
        @Override public boolean bCanSee() { return true; }
        @Override public boolean bCouldSee() { return true; }
        @Override public boolean bSeen() { return true; }
        @Override public float darkMulti() { return 1f; }
        @Override public ResultLight getResultLight(int index) { return null; }
        @Override public zombie.core.textures.ColorInfo lightInfo() { return DEFAULT_LIGHT_INFO; }
        @Override public int lightverts(int index) { return 0xFFFFFFFF; }
        @Override public int resultLightCount() { return 0; }
        @Override public float targetDarkMulti() { return 1f; }
    };

    private zombie.core.properties.PropertyContainer cachedProperties;
    private zombie.erosion.ErosionData.Square erosionData;

    public zombie.iso.IsoChunk chunk;
    public boolean haveRoof;
    public int lightLevel;
    public zombie.iso.IsoGridSquare.ILighting[] lighting = new ILighting[] {
        DEFAULT_LIGHTING, DEFAULT_LIGHTING, DEFAULT_LIGHTING, DEFAULT_LIGHTING
    };

    public zombie.core.properties.PropertyContainer getProperties() {
        if (cachedProperties == null) {
            cachedProperties = zombie.core.properties.PropertyContainer.forTerrain(false, isSolidFloor());
        }
        return cachedProperties;
    }
    public boolean has(zombie.iso.SpriteDetails.IsoObjectType p0) { return false; }
    public zombie.erosion.ErosionData.Square getErosionData() {
        if (erosionData == null) erosionData = new zombie.erosion.ErosionData.Square();
        return erosionData;
    }
    public boolean HasTree() { return false; }
    public void cacheLightInfo() {  }
    public java.util.ArrayList getAnimals(java.util.ArrayList p0) { return p0 != null ? p0 : new java.util.ArrayList(); }
    public zombie.iso.BuildingDef getBuildingDef() { return null; }
    public zombie.iso.objects.IsoDeadBody getDeadBody() { return null; }
    public java.util.List getDeadBodys() { return java.util.Collections.emptyList(); }
    public zombie.iso.IsoObject getDoor(zombie.iso.objects.GridSquareEdgeFacingDirection p0) { return null; }
    public zombie.core.textures.ColorInfo getLightInfo(int p0) { return DEFAULT_LIGHT_INFO; }
    public boolean getOpenAir() { return !haveRoof; }
    public long getRoomID() { return 0; }
    public java.util.List getSpecialObjects() { return java.util.Collections.emptyList(); }
    public java.util.ArrayList getStaticMovingObjects() { return new java.util.ArrayList(); }
    public zombie.iso.objects.IsoTree getTree() { return null; }
    public zombie.vehicles.BaseVehicle getVehicleContainer() { return null; }
    public zombie.iso.IsoWaterGeometry getWater() { return null; }
    public zombie.iso.objects.IsoWindow getWindow(zombie.iso.objects.GridSquareEdgeFacingDirection p0) { return null; }
    public zombie.iso.objects.IsoWindowFrame getWindowFrame(zombie.iso.objects.GridSquareEdgeFacingDirection p0) { return null; }
    public boolean hasRainBlockingTile() { return false; }
    public boolean haveElectricity() { return false; }
    public void invalidateRenderChunkLevel(long p0) {  }
    public boolean isDoorBlockedTo(zombie.iso.IsoGridSquare p0) { return false; }
    public boolean isDoorTo(zombie.iso.IsoGridSquare p0) { return false; }
    public boolean isInARoom() { return false; }
    public boolean isOverlayDone() { return false; }
    public boolean isSeen(int p0) { return true; }
    public boolean isSeenByAnyLocalPlayer() { return true; }
    public boolean isWallTo(zombie.iso.IsoGridSquare p0) { return false; }
    public boolean isWindowBlockedTo(zombie.iso.IsoGridSquare p0) { return false; }
    public boolean isWindowTo(zombie.iso.IsoGridSquare p0) { return false; }
    public zombie.iso.LosUtil.TestResults testVisionAdjacent(int p0, int p1, int p2, boolean p3, boolean p4) { return zombie.iso.LosUtil.TestResults.Clear; }
}
