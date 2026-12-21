package bridgeprobe.hands;

import me.zed_0xff.zombie_buddy.Exposer;
import zombie.characters.IsoGameCharacter;
import zombie.inventory.InventoryItem;

/** Local test plugin. Reads action state through the public game API. */
@Exposer.LuaClass(name = "TimedActionHands")
public final class TimedActionHands {
    public static String read(IsoGameCharacter player) {
        var actions = player.getCharacterActions();
        if (actions.isEmpty()) return "empty";
        var action = actions.get(0);
        if (actions.size() != 1 || action.character != player) return "wrong action";
        if (!action.overrideHandModels) return "no override";
        return hand(action.getPrimaryHandItem(), action.getPrimaryHandMdl()) + "/" +
               hand(action.getSecondaryHandItem(), action.getSecondaryHandMdl());
    }
    private static String hand(InventoryItem item, String model) {
        return item == null ? (model == null ? "-" : model) : item.getFullType() + "#" + item.getID();
    }
}
