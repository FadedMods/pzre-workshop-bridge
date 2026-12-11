package zombie.characters.WornItems;

import java.util.Map;
import java.util.concurrent.ConcurrentHashMap;

public final class BodyLocations {
    private static final Map<String, BodyLocationGroup> groups = new ConcurrentHashMap<>();

    public static BodyLocationGroup getGroup(String id) {
        return groups.computeIfAbsent(id, BodyLocationGroup::new);
    }

    public static void reset() {
        groups.clear();
    }

    public static void installGroup(BodyLocationGroup group) {
        groups.put(group.getId(), group);
    }
}
