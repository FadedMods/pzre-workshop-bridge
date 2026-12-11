package zombie.inventory;

import java.util.ArrayList;
import java.util.Objects;
import zombie.characters.IsoGameCharacter;
import zombie.inventory.types.InventoryContainer;

/** Owns the inventory edits made before a survivor receives a native body. */
public final class StagedItemContainer extends ItemContainer {
    private record Entry(InventoryItem item, ItemContainer source, boolean newItem) {}

    private final IsoGameCharacter owner;
    private final int capacity;
    private final ArrayList<Entry> entries = new ArrayList<>();
    private ItemContainer published;
    private boolean closed;

    public StagedItemContainer(IsoGameCharacter owner, int capacity) {
        super(0, 0);
        this.owner = owner;
        this.capacity = capacity;
    }

    @Override public InventoryItem AddItem(String type) {
        return published == null ? AddItem(InventoryItemFactory.CreateItem(type)) : published.AddItem(type);
    }

    @Override public InventoryItem AddItem(InventoryItem item) {
        if (published != null) return published.AddItem(item);
        if (closed || item == null) return null;
        if (!contains(item)) entries.add(new Entry(item, item.getContainer(), item.isDetached()));
        return item;
    }

    @Override public void Remove(InventoryItem item) {
        if (published != null) published.Remove(item);
        else entries.removeIf(entry -> entry.item() == item);
    }

    @Override public void removeAllItems() {
        if (published != null) published.removeAllItems();
        else entries.clear();
    }

    @Override public void discardCreatedItem(InventoryItem item) {
        if (published != null) published.discardCreatedItem(item);
        else Remove(item);
    }

    @Override public ArrayList<InventoryItem> getItems() {
        if (published != null) return published.getItems();
        var result = new ArrayList<InventoryItem>(entries.size());
        for (Entry entry : entries) result.add(entry.item());
        return result;
    }

    @Override public boolean contains(InventoryItem item) {
        if (published != null) return published.contains(item);
        if (item == null) return false;
        for (Entry entry : entries) if (entry.item() == item) return true;
        return false;
    }

    @Override public InventoryItem getItemWithID(int itemId) {
        if (published != null) return published.getItemWithID(itemId);
        if (itemId == 0) return null;
        for (Entry entry : entries)
            if (entry.item().getID() == itemId) return entry.item();
        return null;
    }

    @Override public boolean isInCharacterInventory(IsoGameCharacter character) {
        return published == null ? !closed && owner == character : published.isInCharacterInventory(character);
    }

    @Override public boolean containsRecursive(InventoryItem item) {
        if (published != null) return published.containsRecursive(item);
        if (contains(item)) return true;
        for (Entry entry : entries) {
            if (entry.item() instanceof InventoryContainer bag) {
                var nested = bag.getInventory();
                if (nested != null && nested.containsRecursive(item)) return true;
            }
        }
        return false;
    }

    @Override public int getCapacity() { return published == null ? capacity : published.getCapacity(); }
    @Override public InventoryItem getContainingItem() { return published == null ? null : published.getContainingItem(); }
    @Override public float getContentsWeight() {
        if (published != null) return published.getContentsWeight();
        float weight = 0f;
        for (Entry entry : entries) weight += entry.item().getWeight();
        return weight;
    }

    public void publishInto(ItemContainer target, Runnable placeEquipment) {
        Objects.requireNonNull(target);
        if (closed || published != null) throw new IllegalStateException("Inventory already left staging");
        for (Entry entry : entries) {
            if (entry.newItem() != entry.item().isDetached() || entry.source() != entry.item().getContainer())
                throw new IllegalStateException("The source of a staged item changed before the survivor was added");
        }
        int moved = 0;
        try {
            for (Entry entry : entries) {
                InventoryItem adopted = entry.newItem() ? target.adopt(entry.item(), true) : target.AddItem(entry.item());
                if (adopted == null) throw new IllegalStateException("The fork rejected a staged survivor item");
                ++moved;
            }
            placeEquipment.run();
        } catch (RuntimeException | Error failure) {
            for (int i = moved - 1; i >= 0; i--) {
                try {
                    Entry entry = entries.get(i);
                    if (entry.newItem()) {
                        target.discardCreatedItem(entry.item());
                        entry.item().cancelInventoryBinding();
                    } else if (entry.source() == null) {
                        target.Remove(entry.item());
                    } else if (entry.source().AddItem(entry.item()) == null) {
                        throw new IllegalStateException("Could not return a staged item to its container");
                    }
                } catch (RuntimeException | Error cleanup) {
                    failure.addSuppressed(cleanup);
                }
            }
            throw failure;
        }
        for (Entry entry : entries) if (entry.newItem()) entry.item().finishInventoryBinding();
        entries.clear();
        published = target;
    }

    public void discard() {
        entries.clear();
        closed = true;
    }
}
