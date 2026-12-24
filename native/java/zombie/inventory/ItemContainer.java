package zombie.inventory;

import java.util.ArrayList;
import java.util.HashSet;
import java.util.function.Predicate;
import pzre.bridge.NativeSurvivorEquipment;
import pzre.bridge.NativeTransactions;
import zombie.characters.IsoGameCharacter;
import zombie.inventory.types.InventoryContainer;

/** A world-scoped reference to a native container. */
public class ItemContainer {
    private final long world;
    private final int id;

    public ItemContainer(long world, int id) {
        this.world = world;
        this.id = id;
    }

    public NativeTransactions.ContainerData nativeData() { return NativeTransactions.containerData(world, id); }

    public InventoryItem getItemWithID(int itemId) {
        return NativeTransactions.contains(world, id, itemId) ? NativeTransactions.item(world, itemId) : null;
    }

    public boolean contains(InventoryItem item) {
        return item != null && getItemWithID(item.getID()) == item;
    }

    public InventoryItem getContainingItem() {
        return NativeTransactions.item(world, nativeData().containingItem());
    }

    public InventoryItem AddItem(String type) {
        if (type == null || !NativeTransactions.isCurrentWorld(world))
            return null;
        return NativeTransactions.item(world, NativeSurvivorEquipment.addItem(world, id, type));
    }

    public InventoryItem AddItem(InventoryItem item) {
        if (item == null || !NativeTransactions.isCurrentWorld(world))
            return null;
        if (item.isDetached())
            return adopt(item, false);
        if (!item.belongsToWorld(world))
            return null;
        int source = NativeTransactions.itemData(world, item.getID()).owner();
        return NativeSurvivorEquipment.moveItem(world, source, id, item.getID()) ? item : null;
    }

    InventoryItem adopt(InventoryItem item, boolean provisional) {
        if (!NativeTransactions.isCurrentWorld(world) || !item.isDetached()) return null;
        int created = NativeSurvivorEquipment.addItem(world, id, item.getFullType());
        if (created == 0) return null;
        try {
            if (!NativeTransactions.adoptItem(world, created, item))
                throw new IllegalStateException("Could not retain the new native item identity");
            item.prepareInventoryBinding(world, created);
            if (!provisional) item.finishInventoryBinding();
            return item;
        } catch (RuntimeException | Error failure) {
            try {
                NativeTransactions.forgetItem(world, created, item);
                if (!NativeSurvivorEquipment.deleteItem(world, id, created))
                    failure.addSuppressed(new IllegalStateException("Could not remove the unused native item"));
            } catch (RuntimeException | Error cleanup) {
                failure.addSuppressed(cleanup);
            }
            item.cancelInventoryBinding();
            throw failure;
        }
    }

    public void discardCreatedItem(InventoryItem item) {
        if (item == null || !contains(item) || !NativeSurvivorEquipment.deleteItem(world, id, item.getID()))
            throw new IllegalStateException("The fork rejected cleanup of a temporary item");
        NativeTransactions.forgetItem(world, item.getID(), item);
    }

    public void Remove(InventoryItem item) {
        if (item != null && contains(item) && !NativeSurvivorEquipment.moveItem(world, id, 0, item.getID()))
            throw new IllegalStateException("The fork rejected item removal");
    }

    public void removeAllItems() {
        for (int item : NativeTransactions.contents(world, id)) {
            if (!NativeSurvivorEquipment.deleteItem(world, id, item))
                throw new IllegalStateException("The fork rejected item deletion");
            NativeTransactions.forgetItem(world, item, null);
        }
    }

    public ArrayList<InventoryItem> getItems() {
        int[] ids = NativeTransactions.contents(world, id);
        var result = new ArrayList<InventoryItem>(ids.length);
        for (int item : ids)
            result.add(NativeTransactions.item(world, item));
        return result;
    }

    public boolean isEmpty() { return NativeTransactions.contents(world, id).length == 0; }

    public boolean isInCharacterInventory(IsoGameCharacter character) {
        return character != null && belongsTo(character.getInventory());
    }

    public int getCapacity() { return (int) readWeight(NativeSurvivorEquipment.readCapacity(world, id)); }
    public void setCapacity(int capacity) {
        if (!NativeTransactions.isCurrentWorld(world) || !NativeSurvivorEquipment.setCapacity(world, id, capacity))
            throw new IllegalStateException("The native container could not accept this capacity");
    }

    public int getEffectiveCapacity(IsoGameCharacter character) { return getCapacity(); }

    public float getContentsWeight() { return readWeight(NativeSurvivorEquipment.readContainerWeight(world, id)); }

    public float getCapacityWeight() { return getContentsWeight(); }

    public boolean hasRoomFor(IsoGameCharacter character, InventoryItem item) {
        return item != null && (contains(item) || hasRoomFor(character, item.getWeight()));
    }

    public boolean hasRoomFor(IsoGameCharacter character, float weight) {
        return Float.isFinite(weight) && weight >= 0f && getCapacityWeight() + weight <= getEffectiveCapacity(character);
    }

    private static float readWeight(float value) {
        if (!Float.isFinite(value) || value < 0f)
            throw new IllegalStateException("Container weight requires its current native inventory");
        return value;
    }

    public ArrayList<InventoryItem> getAllRecurse(Predicate<InventoryItem> predicate) {
        var result = new ArrayList<InventoryItem>();
        collect(predicate, result, new HashSet<>());
        return result;
    }

    private void collect(Predicate<InventoryItem> predicate, ArrayList<InventoryItem> result, HashSet<ItemContainer> visited) {
        if (!visited.add(this))
            return;
        for (InventoryItem item : getItems()) {
            if (predicate.test(item))
                result.add(item);
            if (item instanceof InventoryContainer bag) {
                ItemContainer nested = bag.getInventory();
                if (nested != null)
                    nested.collect(predicate, result, visited);
            }
        }
    }

    public InventoryItem getFirstRecurse(Predicate<InventoryItem> predicate) {
        var matches = getAllRecurse(predicate);
        return matches.isEmpty() ? null : matches.get(0);
    }

    public int getCountRecurse(Predicate<InventoryItem> predicate) { return getAllRecurse(predicate).size(); }

    public InventoryItem getItemWithIDRecursiv(int itemId) { return getFirstRecurse(item -> item.getID() == itemId); }

    public boolean containsRecursive(InventoryItem item) {
        if (item == null)
            return false;
        var owner = item.getContainer();
        return owner != null && owner.belongsTo(this);
    }

    private boolean belongsTo(ItemContainer ancestor) {
        if (ancestor == null)
            return false;
        ItemContainer current = this;
        // The native container ancestry lookup walks up to seven bags.
        for (int depth = 0; current != null && depth <= 7; depth++) {
            if (current == ancestor)
                return true;
            InventoryItem bag = current.getContainingItem();
            current = bag == null ? null : bag.getContainer();
        }
        return false;
    }

    public boolean completeNativeTransfer(InventoryItem item, ItemContainer destination) {
        return destination != this && destination.world == world &&
                NativeTransactions.commit(world, id, destination.id, item.getID());
    }

    public java.lang.String getCustomName() { return null; }
    public zombie.inventory.InventoryItem getFirstTagRecurse(zombie.scripting.objects.ItemTag p0) { return null; }
    public java.lang.String getType() { return null; }
    public zombie.vehicles.VehiclePart getVehiclePart() { return null; }
    public zombie.inventory.InventoryItem haveThisKeyId(int p0) { return null; }
    public boolean isExplored() { return false; }
}
