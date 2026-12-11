package zombie.characters.AttachedItems;

import java.util.ArrayList;
import java.util.List;
import java.util.Objects;
import java.util.function.Consumer;
import pzre.bridge.NativeSurvivorEquipment;
import pzre.bridge.NativeTransactions;
import zombie.characters.IsoGameCharacter;
import zombie.characters.IsoSurvivor;
import zombie.inventory.InventoryItem;

/** A portable list of attachments or the current actor's real hotbar attachments. */
public final class AttachedItems {
    protected final AttachedLocationGroup group;
    private final IsoGameCharacter character;
    private final ArrayList<AttachedItem> detached = new ArrayList<>();

    public AttachedItems(AttachedLocationGroup group) { this(group, null); }

    public AttachedItems(AttachedLocationGroup group, IsoGameCharacter character) {
        this.group = Objects.requireNonNull(group, "group");
        this.character = character;
    }

    private boolean staging() {
        return character == null || character instanceof IsoSurvivor survivor &&
                survivor.getCell() != null && survivor.nativeActor() == null;
    }

    public AttachedLocationGroup getGroup() { return group; }

    private List<AttachedItem> items() {
        if (staging())
            return detached;
        var owner = NativeSurvivorEquipment.owner(character);
        if (owner == null)
            return List.of();
        int[] ids = owner.attached();
        if (ids == null || ids.length == 0)
            return List.of();
        String[] names = owner.attachmentLocations();
        if (names == null || names.length != ids.length)
            throw new IllegalStateException("Native attachment names changed while reading the actor");
        var attachments = new ArrayList<AttachedItem>(ids.length);
        for (int index = 0; index < ids.length; index++) {
            if (ids[index] == 0 || names[index] == null)
                continue;
            InventoryItem item = NativeTransactions.item(owner.world(), ids[index]);
            if (item != null) {
                group.getOrCreateLocation(names[index]);
                attachments.add(new AttachedItem(names[index], item));
            }
        }
        return attachments;
    }

    public int size() { return items().size(); }
    public boolean isEmpty() { return size() == 0; }
    public AttachedItem get(int index) { return items().get(index); }
    public InventoryItem getItemByIndex(int index) { return get(index).getItem(); }

    public InventoryItem getItem(String location) {
        if (!staging()) {
            var owner = NativeSurvivorEquipment.owner(character);
            return owner == null ? null : owner.attachedItem(location);
        }
        for (var entry : detached) {
            if (entry.getLocation().equals(location))
                return entry.getItem();
        }
        return null;
    }

    public String getLocation(InventoryItem item) {
        for (var entry : items()) {
            if (entry.getItem() == item)
                return entry.getLocation();
        }
        return null;
    }

    public boolean contains(InventoryItem item) { return getLocation(item) != null; }

    public void setItem(String location, InventoryItem item) {
        if (!staging()) {
            var owner = NativeSurvivorEquipment.owner(character);
            if (owner == null || !owner.attach(location, item))
                throw new IllegalStateException("The fork rejected this item attachment");
            group.getOrCreateLocation(location);
            return;
        }
        group.checkValid(location);
        detached.removeIf(entry -> entry.getItem() == item || entry.getLocation().equals(location));
        if (item != null) {
            int rank = group.indexOf(location);
            int index = 0;
            while (index < detached.size() && group.indexOf(detached.get(index).getLocation()) <= rank)
                index++;
            detached.add(index, new AttachedItem(location, item));
        }
    }

    public void remove(InventoryItem item) {
        String location = getLocation(item);
        if (location != null)
            setItem(location, null);
    }

    public void clear() {
        if (staging()) {
            detached.clear();
            return;
        }
        for (var entry : items())
            setItem(entry.getLocation(), null);
    }

    public void copyFrom(AttachedItems source) {
        if (source.group != group)
            throw new IllegalArgumentException("Attached items must share an attachment group");
        var entries = List.copyOf(source.items());
        if (character != null) {
            var inventory = character.getInventory();
            for (var entry : entries) {
                if (inventory == null || !inventory.containsRecursive(entry.getItem()))
                    throw new IllegalArgumentException("The survivor must own the copied attachments");
            }
        }
        clear();
        for (var entry : entries)
            setItem(entry.getLocation(), entry.getItem());
    }

    public void forEach(Consumer<AttachedItem> consumer) { items().forEach(consumer); }

    public void publish(NativeSurvivorEquipment.Owner owner) {
        for (var entry : detached) {
            if (!owner.attach(entry.getLocation(), entry.getItem()))
                throw new IllegalStateException("The fork rejected a staged attachment");
        }
    }

    public void finishStaging() { detached.clear(); }
}
