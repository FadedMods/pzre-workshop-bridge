package zombie.characters.WornItems;

import java.util.List;
import java.util.concurrent.CopyOnWriteArrayList;
import zombie.scripting.objects.ItemBodyLocation;

public final class BodyLocation {
    private final ItemBodyLocation id;
    private final List<ItemBodyLocation> hideModel = new CopyOnWriteArrayList<>();
    private boolean multiItem;

    public BodyLocation(BodyLocationGroup group, ItemBodyLocation id) {
        this.id = id;
    }

    public ItemBodyLocation getId() {
        return id;
    }

    public boolean isId(ItemBodyLocation location) {
        return id == location;
    }

    public BodyLocation setHideModel(ItemBodyLocation location) {
        hideModel.add(location);
        return this;
    }

    public boolean isHideModel(ItemBodyLocation location) {
        return hideModel.contains(location);
    }

    public boolean isMultiItem() {
        return multiItem;
    }

    public BodyLocation setMultiItem(boolean multiItem) {
        this.multiItem = multiItem;
        return this;
    }
}
