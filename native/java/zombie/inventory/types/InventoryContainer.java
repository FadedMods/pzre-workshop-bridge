package zombie.inventory.types;

import pzre.bridge.NativeTransactions;
import zombie.inventory.InventoryItem;
import zombie.inventory.ItemContainer;

/** An item backed by an actual nested container in the fork. */
public class InventoryContainer extends InventoryItem {
    public InventoryContainer(long world, int id) {
        super(world, id);
    }

    public InventoryContainer(String fullType) { super(fullType); }

    public ItemContainer getInventory() {
        if (isDetached()) return null;
        long world = nativeWorld();
        return NativeTransactions.container(world, NativeTransactions.itemData(world, getID()).contents());
    }
}
