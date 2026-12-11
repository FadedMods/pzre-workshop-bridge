package pzre.bridge;

import java.util.ArrayList;
import java.util.HashMap;
import zombie.GameWindow;
import zombie.characters.IsoPlayer;
import zombie.core.Color;
import zombie.core.Transaction;
import zombie.inventory.InventoryItem;
import zombie.inventory.ItemContainer;
import zombie.inventory.types.Clothing;
import zombie.inventory.types.Food;
import zombie.inventory.types.HandWeapon;
import zombie.inventory.types.InventoryContainer;
import zombie.inventory.types.WeaponPart;
import zombie.iso.IsoCell;
import zombie.iso.IsoGridSquare;
import zombie.iso.areas.SafeHouse;
import zombie.iso.objects.IsoWorldInventoryObject;

/** Live Java inventory handles for native single-player transfers. */
public final class NativeTransactions {
    private static final int LOOT_ACTOR_UNAVAILABLE = -1;
    private static final int LOOT_SQUARE_UNAVAILABLE = -2;
    private static final int LOOT_DENIED = 0;
    private static final int LOOT_ALLOWED = 1;

    public record ContainerData(int kind, int containingItem, int x, int y, int z) {}
    public record ItemData(int owner, int contents) {}
    public record FluidData(float amount, float capacity, boolean sealed, boolean tainted, boolean poisonous,
                            Color color, int[] types, float[] volumes) {}
    public record FloorItemData(int owner, int x, int y, int z, int index, float offsetX, float offsetY) {}
    private record FloorObject(int owner, IsoWorldInventoryObject object) {}

    private static final HashMap<Integer, InventoryItem> items = new HashMap<>();
    private static final HashMap<Integer, ItemContainer> containers = new HashMap<>();
    private static final HashMap<Integer, FloorObject> floorObjects = new HashMap<>();
    private static volatile boolean nativeBacked;
    private static IsoPlayer activePlayer;
    private static long activeWorld;

    private NativeTransactions() {}

    private static boolean enter(long world) {
        if (!nativeBacked || Thread.currentThread() != GameWindow.gameThread)
            return false;
        var live = NativeActors.localPlayer();
        var player = IsoPlayer.getInstance();
        if (live == null || live.world() != world || player == null)
            return false;
        if (activePlayer != player || activeWorld != world) {
            leaveWorld();
            activePlayer = player;
            activeWorld = world;
        }
        return true;
    }

    private static void leaveWorld() {
        var retired = new ArrayList<>(floorObjects.values());
        floorObjects.clear();
        for (FloorObject floor : retired)
            floor.object().removeFromWorld();
        items.clear();
        containers.clear();
        activePlayer = null;
    }

    private static void dispatch(long world, int item, int source, int destination) {
        if (!enter(world) || activePlayer.isDead())
            return;
        var from = container(world, source);
        var to = container(world, destination);
        if (from != null && to != null) {
            var previous = floorObjects.get(item);
            Transaction.applyNativeMove(activePlayer, item, from, to);
            if (previous != null && previous.owner() == source && !contains(world, source, item) &&
                    floorObjects.remove(item, previous))
                previous.object().removeFromWorld();
        }
    }

    private static int lootPermissionAt(long world, int x, int y, int z) {
        if (!enter(world) || activePlayer.isDead()) return LOOT_ACTOR_UNAVAILABLE;
        IsoCell cell = IsoCell.getInstance();
        IsoGridSquare square = cell == null ? null : cell.getGridSquare(x, y, z);
        if (square == null) return LOOT_SQUARE_UNAVAILABLE;
        return SafeHouse.isSafehouseAllowLoot(square, activePlayer) ? LOOT_ALLOWED : LOOT_DENIED;
    }

    static boolean allowLootAt(int x, int y, int z) {
        var live = NativeActors.localPlayer();
        return live == null || lootPermissionAt(live.world(), x, y, z) != LOOT_DENIED;
    }

    public static ItemContainer playerInventory(IsoPlayer player) {
        var live = NativeActors.localPlayer();
        if (live == null || player != IsoPlayer.getInstance() || !enter(live.world()))
            return null;
        long world = live.world();
        return container(world, readPlayerInventory(world));
    }

    public static ItemContainer container(long world, int id) {
        if (id == 0 || !enter(world))
            return null;
        return containers.computeIfAbsent(id, key -> new ItemContainer(world, key));
    }

    public static ItemContainer townContainer(long world, IsoGridSquare square, int sprite, int occurrence) {
        if (!enter(world)) return null;
        return container(world, readTownContainer(world, square.getX(), square.getY(), square.getZ(), sprite, occurrence));
    }

    public static InventoryItem item(long world, int id) {
        if (id == 0 || !enter(world))
            return null;
        return items.computeIfAbsent(id, key -> switch (NativeSurvivorEquipment.readItemKind(world, key)) {
            case 1 -> new HandWeapon(world, key);
            case 2 -> new InventoryContainer(world, key);
            case 3 -> new Food(world, key);
            case 4, 13 -> new Clothing(world, key);
            case 11 -> new WeaponPart(world, key);
            default -> new InventoryItem(world, key);
        });
    }

    public static boolean adoptItem(long world, int id, InventoryItem item) {
        return id != 0 && enter(world) && items.putIfAbsent(id, item) == null;
    }

    private static long liveItemId(long world, Object value) {
        if (!(value instanceof InventoryItem item) || !item.belongsToWorld(world) || !enter(world)) return -1;
        return Integer.toUnsignedLong(item.getID());
    }

    public static void forgetItem(long world, int id, InventoryItem item) {
        if (enter(world)) {
            retireFloorObject(id);
            if (item == null)
                items.remove(id);
            else
                items.remove(id, item);
        }
    }

    public static boolean isCurrentWorld(long world) { return enter(world); }

    public static ContainerData containerData(long world, int id) {
        int[] values = enter(world) ? readContainer(world, id) : null;
        if (values == null)
            throw new IllegalStateException("Container is outside the current native inventory");
        return new ContainerData(values[0], values[1], values[2], values[3], values[4]);
    }

    public static ItemData itemData(long world, int id) {
        int[] values = enter(world) ? readItem(world, id) : null;
        if (values == null)
            throw new IllegalStateException("Item is outside the current native inventory");
        return new ItemData(values[0], values[1]);
    }

    public static String itemFullType(long world, int id) {
        String type = enter(world) ? readItemFullType(world, id) : null;
        if (type == null)
            throw new IllegalStateException("Item type is outside the current native inventory");
        return type;
    }

    public static FluidData itemFluid(long world, int id) {
        float[] data = readItemFluid(world, id);
        if (data == null) return null;
        int flags = (int)data[2];
        var types = new int[8];
        var volumes = new float[8];
        for (int i = 0; i < types.length; i++) {
            types[i] = (int)data[6 + 2 * i];
            volumes[i] = data[7 + 2 * i];
        }
        return new FluidData(data[0], data[1], (flags & 1) != 0, (flags & 2) != 0, (flags & 4) != 0,
                new Color(data[3], data[4], data[5]), types, volumes);
    }

    public static int[] contents(long world, int container) {
        int[] ids = enter(world) ? readContents(world, container) : null;
        if (ids == null)
            throw new IllegalStateException("Container is outside the current native inventory");
        return ids;
    }

    public static ArrayList<IsoWorldInventoryObject> floorItems(long world, IsoGridSquare square) {
        if (!enter(world)) return new ArrayList<>();
        int owner = readFloorContainer(world, square.getX(), square.getY(), square.getZ());
        int[] ids = owner == 0 ? null : readContents(world, owner);
        if (ids == null) return new ArrayList<>();
        var result = new ArrayList<IsoWorldInventoryObject>(ids.length);
        for (int id : ids)
            result.add(worldObject(world, owner, id, square));
        return result;
    }

    public static FloorItemData floorItemData(long world, int id) {
        int[] data = enter(world) ? readFloorItem(world, id) : null;
        if (data == null) return null;
        return new FloorItemData(data[0], data[1], data[2], data[3], data[4],
                Float.intBitsToFloat(data[5]), Float.intBitsToFloat(data[6]));
    }

    public static IsoWorldInventoryObject worldItem(long world, int id) {
        FloorItemData data = floorItemData(world, id);
        IsoCell cell = IsoCell.getInstance();
        if (data == null || cell == null) return null;
        IsoGridSquare square = cell.getGridSquare(data.x(), data.y(), data.z());
        return square == null ? null : worldObject(world, data.owner(), id, square);
    }

    private static IsoWorldInventoryObject worldObject(long world, int owner, int id, IsoGridSquare square) {
        FloorObject cached = floorObjects.get(id);
        if (cached != null && cached.owner() == owner && cached.object().location() == square)
            return cached.object();
        retireFloorObject(id);
        var object = new IsoWorldInventoryObject(world, owner, id, square);
        floorObjects.put(id, new FloorObject(owner, object));
        object.addToWorld();
        return object;
    }

    private static void retireFloorObject(int id) {
        FloorObject retired = floorObjects.remove(id);
        if (retired != null)
            retired.object().removeFromWorld();
    }

    public static boolean contains(long world, int container, int item) {
        return enter(world) && checkContents(world, container, item);
    }

    public static boolean commit(long world, int source, int destination, int item) {
        return enter(world) && commitMove(world, item, source, destination);
    }

    private static native int[] readContainer(long world, int container);
    private static native int[] readItem(long world, int item);
    public static native float readFoodHunger(long world, int item);
    public static native boolean setFoodHunger(long world, int item, float hunger);
    public static native int readFoodQuality(long world, int item);
    public static native int readFoodPoison(long world, int item);
    public static native boolean setFoodPoison(long world, int item, int power);
    public static native float readItemAge(long world, int item);
    public static native boolean setItemAge(long world, int item, float age);
    public static native float readItemSharpness(long world, int item);
    public static native boolean setItemSharpness(long world, int item, float sharpness);
    public static native int readItemUses(long world, int item, boolean maximum);
    public static native boolean setItemUses(long world, int item, int uses);
    private static native float[] readItemFluid(long world, int item);
    public static native int fluidId(long world, String name);
    public static native String fluidName(long world, int id);
    public static native boolean updateItemFluid(long world, int item, int change, int id, float amount);
    public static native boolean transferItemFluid(long world, int from, int to, float amount, boolean copy);
    private static native String readItemFullType(long world, int item);
    private static native int[] readContents(long world, int container);
    private static native int readFloorContainer(long world, int x, int y, int z);
    private static native int readTownContainer(long world, int x, int y, int z, int sprite, int occurrence);
    private static native int[] readFloorItem(long world, int item);
    private static native int readPlayerInventory(long world);
    private static native boolean checkContents(long world, int container, int item);
    private static native boolean commitMove(long world, int id, int source, int destination);
}
