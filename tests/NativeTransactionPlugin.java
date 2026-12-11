package bridgeprobe.transactions;

import com.fadedmods.fjl.api.FJLContext;
import com.fadedmods.fjl.api.FJLPlugin;
import zombie.characters.IsoPlayer;

public final class NativeTransactionPlugin implements FJLPlugin {
    @Override
    public void onLoad(FJLContext context) {
        context.getRuntime().on("OnGameStart", args -> {
            var player = IsoPlayer.getInstance();
            var inventory = player == null ? null : player.getInventory();
            if (inventory == null)
                return;
            for (var item : inventory.getItems()) {
                if (item.getFullType().equals("Base.Hammer"))
                    System.out.println("Java transaction probe loaded Hammer " + Integer.toUnsignedString(item.getID()));
            }
        });
    }
}
