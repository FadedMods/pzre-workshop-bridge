package zombie.characters.AttachedItems;

import java.util.LinkedHashMap;
import java.util.Map;

public final class AttachedLocations {
    private static final Map<String, AttachedLocationGroup> groups = new LinkedHashMap<>();

    public AttachedLocations() {}

    public static synchronized AttachedLocationGroup getGroup(String id) {
        return groups.computeIfAbsent(id, AttachedLocationGroup::new);
    }

    public static synchronized void Reset() { groups.clear(); }
}
