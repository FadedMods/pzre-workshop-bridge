package pzre.bridge;

import zombie.characters.IsoGameCharacter;
import zombie.characters.IsoPlayer;
import zombie.characters.IsoSurvivor;
import zombie.inventory.InventoryItem;

/** Fork inventory and equipment operations scoped to the current native world. */
public final class NativeSurvivorEquipment {
    private NativeSurvivorEquipment() {}

    public record Owner(long world, long id) {
        public InventoryItem hand(boolean secondary) {
            return NativeTransactions.item(world, getHand(world, id, secondary));
        }

        public boolean setHandItem(boolean secondary, InventoryItem item) {
            return matchesWorld(item) && setHand(world, id, secondary, itemId(item));
        }

        public int[] worn() {
            return readWorn(world, id);
        }

        public boolean wear(String location, InventoryItem item) {
            return matchesWorld(item) && setWorn(world, id, location, itemId(item));
        }

        public boolean undress(InventoryItem item) {
            return matchesWorld(item) && removeWorn(world, id, itemId(item));
        }

        public int[] attached() { return readAttachedItems(world, id); }

        public String[] attachmentLocations() { return readAttachedLocations(world, id); }

        public InventoryItem attachedItem(String location) {
            return NativeTransactions.item(world, getAttachedItem(world, id, location));
        }

        public boolean attach(String location, InventoryItem item) {
            return matchesWorld(item) && setAttached(world, id, location, itemId(item));
        }

        public boolean refresh() { return refreshEquipment(world, id); }

        private boolean matchesWorld(InventoryItem item) {
            return item == null || item.belongsToWorld(world);
        }

        private static int itemId(InventoryItem item) { return item == null ? 0 : item.getID(); }
    }

    public static Owner owner(IsoGameCharacter character) {
        if (character instanceof IsoSurvivor survivor) {
            var body = survivor.nativeActor();
            return body == null ? null : new Owner(body.world(), body.id());
        }
        if (character instanceof IsoPlayer player && player == IsoPlayer.getInstance()) {
            var current = NativeActors.localPlayer();
            return current == null ? null : new Owner(current.world(), 0);
        }
        return null;
    }

    public static String[] bodyLocations() {
        var player = NativeActors.localPlayer();
        return player == null ? null : readBodyLocationCatalog(player.world());
    }

    public static String[] attachmentLocations() {
        var player = NativeActors.localPlayer();
        return player == null ? null : readAttachmentCatalog(player.world());
    }

    public static float definitionWeight(String fullType) {
        var player = NativeActors.localPlayer();
        return player == null ? Float.NaN : readDefinitionWeight(player.world(), fullType);
    }

    public static int definitionCondition(String fullType) {
        var player = NativeActors.localPlayer();
        return player == null ? -1 : getDefinitionCondition(player.world(), fullType);
    }

    public static int definitionKind(String fullType) {
        var player = NativeActors.localPlayer();
        return player == null ? -1 : readDefinitionKind(player.world(), fullType);
    }

    public static String definitionBodyLocation(String fullType) {
        var player = NativeActors.localPlayer();
        return player == null ? null : readDefinitionBodyLocation(player.world(), fullType);
    }

    private static native int getHand(long world, long actor, boolean secondary);
    private static native boolean setHand(long world, long actor, boolean secondary, int item);
    private static native int[] readWorn(long world, long actor);
    private static native boolean setWorn(long world, long actor, String location, int item);
    private static native boolean removeWorn(long world, long actor, int item);
    private static native boolean refreshEquipment(long world, long actor);
    private static native String[] readBodyLocationCatalog(long world);
    private static native String[] readAttachmentCatalog(long world);
    private static native int[] readAttachedItems(long world, long actor);
    private static native String[] readAttachedLocations(long world, long actor);
    private static native int getAttachedItem(long world, long actor, String location);
    private static native boolean setAttached(long world, long actor, String location, int item);
    private static native float readDefinitionWeight(long world, String fullType);
    private static native int getDefinitionCondition(long world, String fullType);
    private static native int readDefinitionKind(long world, String fullType);
    private static native String readDefinitionBodyLocation(long world, String fullType);

    public static native String readBodyLocation(long world, int item);
    public static native int readItemKind(long world, int item);
    public static native long readClothingAppearance(long world, int item);
    public static native boolean writeClothingAppearance(long world, int item, int tint, int texture);
    public static native int addItem(long world, int owner, String fullType);
    public static native boolean moveItem(long world, int source, int destination, int item);
    public static native boolean deleteItem(long world, int owner, int item);
    public static native int getCondition(long world, int item, boolean maximum);
    public static native boolean setCondition(long world, int item, int value);
    public static native boolean isFavorite(long world, int item);
    public static native boolean setFavorite(long world, int item, boolean favorite);
    public static native boolean isEquipped(long world, int item);
    public static native float readCapacity(long world, int owner);
    public static native boolean setCapacity(long world, int owner, int capacity);
    public static native float readContainerWeight(long world, int owner);
    public static native float readItemWeight(long world, int item);
}
