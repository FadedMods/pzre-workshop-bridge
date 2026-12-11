package zombie.characters.WornItems;

import zombie.inventory.InventoryItem;
import zombie.scripting.objects.ItemBodyLocation;

public final class WornItem {
    private final ItemBodyLocation location;
    private final InventoryItem item;

    public WornItem(ItemBodyLocation location, InventoryItem item) {
        this.location = location;
        this.item = item;
    }

    public ItemBodyLocation getLocation() { return location; }
    public InventoryItem getItem() { return item; }
}
