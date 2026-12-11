package zombie.characters.AttachedItems;

import java.util.ArrayList;
import java.util.Objects;

public final class AttachedLocationGroup {
    protected final String id;
    protected final ArrayList<AttachedLocation> locations = new ArrayList<>();

    public AttachedLocationGroup(String id) { this.id = Objects.requireNonNull(id, "id"); }

    public AttachedLocation getLocation(String location) {
        int index = indexOf(location);
        return index < 0 ? null : locations.get(index);
    }

    public AttachedLocation getOrCreateLocation(String location) {
        if (location == null || location.isEmpty())
            throw new IllegalArgumentException("Attachment location requires a name");
        var existing = getLocation(location);
        if (existing != null)
            return existing;
        var created = new AttachedLocation(this, location);
        locations.add(created);
        return created;
    }

    public AttachedLocation getLocationByIndex(int index) { return locations.get(index); }
    public int size() { return locations.size(); }

    public int indexOf(String location) {
        for (int index = 0; index < locations.size(); index++) {
            if (locations.get(index).id.equals(location))
                return index;
        }
        return -1;
    }

    public void checkValid(String location) {
        if (indexOf(location) < 0)
            throw new IllegalArgumentException("Unknown attachment location " + location);
    }
}
