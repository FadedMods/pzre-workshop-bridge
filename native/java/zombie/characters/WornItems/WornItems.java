package zombie.characters.WornItems;

import java.util.ArrayList;
import java.util.List;
import java.util.Objects;
import java.util.function.Consumer;
import pzre.bridge.NativeSurvivorEquipment;
import pzre.bridge.NativeTransactions;
import zombie.characters.IsoGameCharacter;
import zombie.characters.IsoSurvivor;
import zombie.core.skinnedmodel.visual.ItemVisuals;
import zombie.inventory.InventoryItem;
import zombie.inventory.ItemContainer;
import zombie.inventory.InventoryItemFactory;
import zombie.scripting.objects.ItemBodyLocation;

/** A wardrobe snapshot or a live view of an actor's fork equipment slots. */
public final class WornItems {
    private final BodyLocationGroup group;
    private final IsoGameCharacter character;
    private final ArrayList<WornItem> detached = new ArrayList<>();

    public WornItems(BodyLocationGroup group) { this(group, null); }

    public WornItems(BodyLocationGroup group, IsoGameCharacter character) {
        this.group = Objects.requireNonNull(group, "group");
        this.character = character;
    }

    private boolean staging() {
        return character == null || character instanceof IsoSurvivor survivor &&
                survivor.getCell() != null && survivor.nativeActor() == null;
    }

    public BodyLocationGroup getBodyLocationGroup() { return group; }

    public List<WornItem> getItems() {
        if (staging())
            return detached;
        var owner = NativeSurvivorEquipment.owner(character);
        int[] ids = owner == null ? null : owner.worn();
        if (ids == null || ids.length == 0)
            return List.of();
        var result = new ArrayList<WornItem>(ids.length);
        for (int id : ids) {
            InventoryItem item = NativeTransactions.item(owner.world(), id);
            if (item == null)
                continue;
            ItemBodyLocation location = item.getBodyLocation();
            if (location != null) {
                group.getOrCreateLocation(location);
                result.add(new WornItem(location, item));
            }
        }
        return result;
    }

    public int size() { return getItems().size(); }
    public boolean isEmpty() { return size() == 0; }
    public WornItem get(int index) { return getItems().get(index); }
    public InventoryItem getItemByIndex(int index) { return get(index).getItem(); }

    public InventoryItem getItemById(int id) {
        for (var entry : getItems()) {
            if (entry.getItem().getID() == id)
                return entry.getItem();
        }
        return null;
    }

    public InventoryItem getItem(ItemBodyLocation location) {
        for (var entry : getItems()) {
            if (entry.getLocation() == location)
                return entry.getItem();
        }
        return null;
    }

    public ItemBodyLocation getLocation(InventoryItem item) {
        for (var entry : getItems()) {
            if (entry.getItem() == item)
                return entry.getLocation();
        }
        return null;
    }

    public boolean contains(InventoryItem item) { return getLocation(item) != null; }

    public void setItem(ItemBodyLocation location, InventoryItem item) {
        Objects.requireNonNull(location, "location");
        if (staging()) {
            BodyLocation slot = group.getOrCreateLocation(location);
            detached.removeIf(entry -> entry.getItem() == item ||
                    ((!slot.isMultiItem() || item == null) && entry.getLocation() == location));
            if (item != null)
                insert(location, item);
            return;
        }
        var owner = NativeSurvivorEquipment.owner(character);
        if (owner == null || !owner.wear(location.toString(), item))
            throw new IllegalStateException("The fork rejected this worn item or body location");
        group.getOrCreateLocation(location);
    }

    private void insert(ItemBodyLocation location, InventoryItem item) {
        var locations = group.getAllLocations();
        int rank = locations.indexOf(group.getLocation(location));
        int index = 0;
        while (index < detached.size() &&
                locations.indexOf(group.getLocation(detached.get(index).getLocation())) <= rank) {
            index++;
        }
        detached.add(index, new WornItem(location, item));
    }

    public void remove(InventoryItem item) {
        if (item == null)
            return;
        if (staging()) {
            detached.removeIf(entry -> entry.getItem() == item);
            return;
        }
        var owner = NativeSurvivorEquipment.owner(character);
        if (owner == null || !owner.undress(item))
            throw new IllegalStateException("The fork rejected worn item removal");
    }

    public void clear() {
        if (staging()) {
            detached.clear();
            return;
        }
        var owner = NativeSurvivorEquipment.owner(character);
        if (owner != null && !owner.undress(null))
            throw new IllegalStateException("The fork rejected clearing this wardrobe");
    }

    public void copyFrom(WornItems source) {
        if (source.group != group)
            throw new IllegalArgumentException("Worn items must share a body location group");
        var entries = List.copyOf(source.getItems());
        if (character != null) {
            var inventory = character.getInventory();
            for (var entry : entries) {
                if (inventory == null || !inventory.containsRecursive(entry.getItem()))
                    throw new IllegalArgumentException("The survivor must own the copied worn items");
            }
        }
        clear();
        for (var entry : entries)
            setItem(entry.getLocation(), entry.getItem());
    }

    public void forEach(Consumer<WornItem> consumer) { getItems().forEach(consumer); }

    public void getItemVisuals(ItemVisuals visuals) {
        visuals.clear();
        for (var entry : getItems()) {
            var visual = entry.getItem().getVisual();
            if (visual != null) visuals.add(visual);
        }
    }

    public void setFromItemVisuals(ItemVisuals visuals) {
        if (character != null) {
            replaceWithOutfit(visuals, character.getInventory());
            return;
        }
        clear();
        for (var visual : visuals) {
            var item = visual.getInventoryItem();
            if (item == null) item = InventoryItemFactory.CreateItem(visual.getItemType());
            if (item == null) continue;
            ItemBodyLocation location = item.getBodyLocation();
            if (location != null) setItem(location, item);
        }
    }

    private void replaceWithOutfit(ItemVisuals visuals, ItemContainer inventory) {
        if (inventory == null) throw new IllegalStateException("An outfit requires this character's inventory");
        var before = List.copyOf(getItems());
        var prepared = new ArrayList<WornItem>();
        var created = new ArrayList<InventoryItem>();
        boolean changingSlots = false;
        try {
            for (var visual : visuals) {
                InventoryItem item = visual.getInventoryItem();
                if (item == null || !inventory.containsRecursive(item)) {
                    if (NativeSurvivorEquipment.definitionBodyLocation(visual.getItemType()) == null)
                        continue;
                    item = inventory.AddItem(visual.getItemType());
                    if (item == null) throw new IllegalStateException("Could not create outfit item " + visual.getItemType());
                    created.add(item);
                    item.applyOutfitVisual(visual);
                }
                ItemBodyLocation location = item.getBodyLocation();
                if (location == null) throw new IllegalStateException("Outfit item has no native clothing slot");
                prepared.add(new WornItem(location, item));
            }
            if (!visuals.isEmpty() && prepared.isEmpty())
                throw new IllegalStateException("None of the outfit's garments exist in the active native wardrobe");
            changingSlots = true;
            clear();
            for (var garment : prepared) setItem(garment.getLocation(), garment.getItem());
        } catch (RuntimeException | Error failure) {
            if (changingSlots) {
                try {
                    clear();
                    for (var garment : before) setItem(garment.getLocation(), garment.getItem());
                } catch (RuntimeException | Error cleanup) {
                    failure.addSuppressed(cleanup);
                }
            }
            for (InventoryItem item : created) {
                try {
                    inventory.discardCreatedItem(item);
                } catch (RuntimeException | Error cleanup) {
                    failure.addSuppressed(cleanup);
                }
            }
            throw failure;
        }
    }

    public void publish(NativeSurvivorEquipment.Owner owner) {
        for (var entry : detached) {
            if (!owner.wear(entry.getLocation().toString(), entry.getItem()))
                throw new IllegalStateException("The fork rejected a staged worn item");
        }
    }

    public void finishStaging() { detached.clear(); }

    public void addItemsToItemContainer(ItemContainer container) {
        for (var entry : getItems()) {
            var item = entry.getItem();
            if (!container.contains(item) && container.AddItem(item) == null)
                throw new IllegalStateException("The fork rejected transfer of a worn item");
        }
    }
}
