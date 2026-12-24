package zombie.iso.objects;

import pzre.bridge.NativeTransactions;
import pzre.bridge.NativeTransactions.FloorItemData;
import zombie.core.opengl.Shader;
import zombie.core.textures.ColorInfo;
import zombie.inventory.InventoryItem;
import zombie.iso.IItemProvider;
import zombie.iso.IsoGridSquare;
import zombie.iso.IsoObject;

public class IsoWorldInventoryObject extends IsoObject implements IItemProvider {
    private final long world;
    private final int floor;
    private final int id;
    private boolean present;
    private InventoryItem attached;

    public IsoWorldInventoryObject(long world, int floor, int id, IsoGridSquare square) {
        super(square);
        this.world = world;
        this.floor = floor;
        this.id = id;
    }

    public IsoGridSquare location() { return super.getSquare(); }

    public void addToWorld() {
        if (data() == null) {
            removeFromWorld();
            return;
        }
        if (present && attached != null) return;
        present = true;
        attached = getItem();
        if (attached != null) attached.setWorldItem(this);
    }

    public void removeFromWorld() {
        present = false;
        if (attached != null) attached.setWorldItem(null);
        attached = null;
    }

    @Override public InventoryItem getItem() { return present ? NativeTransactions.item(world, id) : null; }

    @Override public IsoGridSquare getSquare() { return !present || data() == null ? null : location(); }

    @Override public int getWorldObjectIndex() {
        FloorItemData data = present ? data() : null;
        return data == null ? -1 : data.index();
    }

    public float getOffX() { return requireData().offsetX(); }
    public float getOffY() { return requireData().offsetY(); }
    public float getWorldPosX() { return getX() + getOffX(); }
    public float getWorldPosY() { return getY() + getOffY(); }

    public void render(float x, float y, float z, ColorInfo color, boolean attachments, boolean shadows, Shader shader) {}

    private FloorItemData data() {
        FloorItemData data = NativeTransactions.floorItemData(world, id);
        IsoGridSquare square = location();
        return data != null && data.owner() == floor && data.x() == square.getX() && data.y() == square.getY()
                && data.z() == square.getZ() ? data : null;
    }

    private FloorItemData requireData() {
        FloorItemData data = present ? data() : null;
        if (data == null) throw new IllegalStateException("Item is no longer at this location");
        return data;
    }

    public float xoff;
    public float yoff;
    public float zoff;
    public zombie.iso.IsoGridSquare getRenderSquare() { return null; }
}
