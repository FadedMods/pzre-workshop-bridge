package zombie.characters.WornItems;

import java.util.LinkedHashMap;
import java.util.List;
import java.util.Map;
import zombie.scripting.objects.ItemBodyLocation;

public class BodyLocationGroup {
    private final String id;
    private final Map<ItemBodyLocation, BodyLocation> locations = new LinkedHashMap<>();

    public BodyLocationGroup(String id) {
        this.id = id;
    }

    public String getId() {
        return id;
    }

    public synchronized BodyLocation getLocation(ItemBodyLocation location) {
        return locations.get(location);
    }

    public synchronized BodyLocation getOrCreateLocation(ItemBodyLocation location) {
        return locations.computeIfAbsent(location, key -> new BodyLocation(this, key));
    }

    public synchronized List<BodyLocation> getAllLocations() {
        return List.copyOf(locations.values());
    }

    public synchronized int size() {
        return locations.size();
    }

    public void setHideModel(ItemBodyLocation from, ItemBodyLocation target) {
        BodyLocation location = getOrCreateLocation(from);
        getOrCreateLocation(target);
        if (!location.isHideModel(target)) location.setHideModel(target);
    }

    public boolean isHideModel(ItemBodyLocation from, ItemBodyLocation target) {
        BodyLocation location = getLocation(from);
        return location != null && location.isHideModel(target);
    }
}
