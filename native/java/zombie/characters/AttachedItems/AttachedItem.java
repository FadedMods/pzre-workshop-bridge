package zombie.characters.AttachedItems;

import zombie.inventory.InventoryItem;

public final class AttachedItem {
    private final String location;
    private final InventoryItem item;

    public AttachedItem(String location, InventoryItem item) {
        this.location = location;
        this.item = item;
    }

    public String getLocation() { return location; }
    public InventoryItem getItem() { return item; }
}
