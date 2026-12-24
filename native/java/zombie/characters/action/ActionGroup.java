package zombie.characters.action;

import java.util.HashMap;
import java.util.Locale;
import java.util.Map;

public final class ActionGroup {
    private final String groupName;
    private final Map<String, ActionState> states = new HashMap<>();

    ActionGroup() { this("player"); }

    public ActionGroup(String groupName) {
        this.groupName = groupName == null || groupName.isBlank() ? "player" : groupName;
        for (String state : new String[]{"idle", "pathfind", "climbfence", "climbwall", "climbwindow",
                "openwindow", "closewindow", "falling", "onground", "getup"})
            states.put(state, new ActionState(state));
    }

    public String getName() { return groupName; }

    /** Stock animation startup. Mounted-animal packs inject the graph that matches getName(). */
    public void load() { }

    public ActionState findState(String name) { return name == null ? null : states.get(name.toLowerCase(Locale.ROOT)); }

    public ActionState getOrCreate(String name) {
        return states.computeIfAbsent(name.toLowerCase(Locale.ROOT), ActionState::new);
    }

    public static zombie.characters.action.ActionGroup getActionGroup(java.lang.String p0) { return null; }
}
