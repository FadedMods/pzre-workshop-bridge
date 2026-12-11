package bridgeprobe.transactions.mixin;

import org.spongepowered.asm.mixin.Mixin;
import org.spongepowered.asm.mixin.gen.Accessor;
import zombie.network.fields.ContainerID;

@Mixin(targets = "zombie.core.Transaction$TransactionEntry")
public interface NativeTransactionEntryAccess {
    @Accessor("itemId") Integer probeItemId();
    @Accessor("sourceId") ContainerID probeSourceId();
    @Accessor("destinationId") ContainerID probeDestinationId();
}
