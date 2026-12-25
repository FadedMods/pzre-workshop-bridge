package zombie.entity.components.crafting.recipe;

import java.util.ArrayList;
import zombie.inventory.InventoryItem;

public class ItemDataList {
    private final ArrayList<InventoryItem> items = new ArrayList<>();
    public ItemDataList(int capacity) {}
    public int size() { return items.size(); }
    public InventoryItem getItem(int index) { return index >= 0 && index < items.size() ? items.get(index) : null; }
    public void addItem(InventoryItem item) { if (item != null) items.add(item); }
    public void clear() { items.clear(); }
}
