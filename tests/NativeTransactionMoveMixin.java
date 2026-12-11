package bridgeprobe.transactions.mixin;

import java.util.IdentityHashMap;
import java.util.Map;
import org.spongepowered.asm.mixin.Final;
import org.spongepowered.asm.mixin.Mixin;
import org.spongepowered.asm.mixin.Shadow;
import org.spongepowered.asm.mixin.Unique;
import org.spongepowered.asm.mixin.injection.At;
import org.spongepowered.asm.mixin.injection.Coerce;
import org.spongepowered.asm.mixin.injection.Inject;
import org.spongepowered.asm.mixin.injection.callback.CallbackInfoReturnable;
import zombie.core.Transaction;
import zombie.inventory.InventoryItem;
import zombie.network.fields.ContainerID.ContainerType;
import zombie.network.fields.character.ConnectionPlayer;

@Mixin(Transaction.class)
public abstract class NativeTransactionMoveMixin {
    @Shadow @Final protected ConnectionPlayer player;
    @Unique private final Map<Object, InventoryItem> probeOriginals = new IdentityHashMap<>();

    @Inject(method = "updateItem(Lzombie/core/Transaction$TransactionEntry;)Z", at = @At("HEAD"), require = 1)
    private void probeStart(@Coerce Object entry, CallbackInfoReturnable<Boolean> callback) {
        if (probeOriginals.containsKey(entry))
            throw new IllegalStateException("Duplicate Java transaction entry");
        probeOriginals.put(entry, null);
    }

    @Inject(method = "updateItem(Lzombie/core/Transaction$TransactionEntry;)Z", at = @At(value = "INVOKE",
            target = "Lzombie/inventory/ItemContainer;getItemWithID(I)Lzombie/inventory/InventoryItem;", ordinal = 0), require = 1)
    private void probeBefore(@Coerce Object entry, CallbackInfoReturnable<Boolean> callback) {
        var data = (NativeTransactionEntryAccess) entry;
        var local = player.getPlayer();
        var source = data.probeSourceId().getContainer();
        var destination = data.probeDestinationId().getContainer();
        var original = source.getItemWithID(data.probeItemId());
        if (!probeOriginals.containsKey(entry) || original == null || local == null || source == destination ||
                original.getContainer() != source || destination.contains(original) || !source.contains(original) ||
                local.getInventory() != destination || !destination.isInCharacterInventory(local) ||
                data.probeSourceId().getContainerType() != ContainerType.Floor)
            throw new IllegalStateException("Native item ownership was not visible before the move");
        probeOriginals.put(entry, original);
    }

    @Inject(method = "updateItem(Lzombie/core/Transaction$TransactionEntry;)Z", at = @At("RETURN"), require = 1)
    private void probeAfter(@Coerce Object entry, CallbackInfoReturnable<Boolean> callback) {
        var data = (NativeTransactionEntryAccess) entry;
        var original = probeOriginals.remove(entry);
        var source = data.probeSourceId().getContainer();
        var destination = data.probeDestinationId().getContainer();
        if (!Boolean.TRUE.equals(callback.getReturnValue()) || original == null ||
                source.contains(original) || destination.getItemWithID(original.getID()) != original ||
                original.getContainer() != destination)
            throw new IllegalStateException("Native transfer did not preserve the original item identity");
        System.out.println("Java transaction probe committed " + original.getFullType() + " " +
                Integer.toUnsignedString(original.getID()));
    }
}
