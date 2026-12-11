package zombie.core;

import java.util.ArrayList;
import java.util.List;
import zombie.characters.IsoPlayer;
import zombie.inventory.ItemContainer;
import zombie.network.fields.ContainerID;
import zombie.network.fields.character.ConnectionPlayer;

/** Delivers native item moves through the stock Java transaction path. */
public abstract class Transaction {
    protected final List<TransactionEntry> entries = new ArrayList<>();
    protected final ConnectionPlayer player = new ConnectionPlayer();

    public static class TransactionEntry {
        public final Integer itemId;
        public final ContainerID sourceId = new ContainerID();
        public final ContainerID destinationId = new ContainerID();

        public TransactionEntry(Integer itemId) { this.itemId = itemId; }
    }

    public boolean update() {
        for (var entry : entries) {
            if (!updateItem(entry))
                return false;
        }
        return true;
    }

    private boolean updateItem(TransactionEntry entry) {
        var source = entry.sourceId.getContainer();
        var destination = entry.destinationId.getContainer();
        if (source == null || destination == null || entry.itemId == null)
            return false;
        // Keep this lookup in the method body. Stock mixins observe the item here,
        // after resolving both endpoints and before the native move commits.
        var item = source.getItemWithID(entry.itemId);
        return item != null && item.getContainer() == source && source.completeNativeTransfer(item, destination);
    }

    public static void applyNativeMove(IsoPlayer player, int id, ItemContainer source, ItemContainer destination) {
        var transfer = new Transaction() {};
        transfer.player.set(player);
        var entry = new TransactionEntry(id);
        entry.sourceId.set(source);
        entry.destinationId.set(destination);
        transfer.entries.add(entry);
        transfer.update();
    }
}
