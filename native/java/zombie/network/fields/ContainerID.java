package zombie.network.fields;

import zombie.inventory.ItemContainer;

/** A resolved container endpoint for a native item transaction. */
public class ContainerID {
    public enum ContainerType {
        Undefined, DeadBody, WorldObject, IsoObject, ObjectContainer, ObjectInVehicle,
        Vehicle, PlayerInventory, InventoryContainer, Floor
    }

    public ContainerType containerType = ContainerType.Undefined;
    public int x;
    public int y;
    public byte z;
    private ItemContainer container;

    public ContainerType getContainerType() { return containerType; }

    public ItemContainer getContainer() { return container; }

    public void set(ItemContainer value) {
        var data = value == null ? null : value.nativeData();
        container = value;
        containerType = data == null ? ContainerType.Undefined : switch (data.kind()) {
            case 0 -> ContainerType.PlayerInventory;
            case 1 -> ContainerType.InventoryContainer;
            case 2 -> ContainerType.ObjectContainer;
            case 3 -> ContainerType.Floor;
            case 4 -> ContainerType.DeadBody;
            case 5 -> ContainerType.Vehicle;
            default -> ContainerType.Undefined;
        };
        x = data == null ? 0 : data.x();
        y = data == null ? 0 : data.y();
        z = data == null ? 0 : (byte) data.z();
    }
}
