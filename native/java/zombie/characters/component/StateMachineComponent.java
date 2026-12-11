package zombie.characters.component;

import java.util.HashMap;
import java.util.Locale;
import java.util.Map;
import java.util.Objects;
import pzre.bridge.NativeTraversal;
import zombie.ai.State;
import zombie.ai.states.ClimbOverFenceState;
import zombie.ai.states.ClimbThroughWindowState;
import zombie.ai.states.GenericDefaultState;
import zombie.ai.states.OpenWindowState;
import zombie.ai.states.PathFindState;
import zombie.characters.IsoGameCharacter;

/** Reports the native survivor action using the states a Java mod has registered. */
public final class StateMachineComponent {
    private final IsoGameCharacter owner;
    private final Map<String, State> states = new HashMap<>();
    private State defaultState = GenericDefaultState.instance();

    public StateMachineComponent(IsoGameCharacter owner) {
        this.owner = Objects.requireNonNull(owner);
        registerAIState("climbfence", ClimbOverFenceState.instance());
        registerAIState("climbwindow", ClimbThroughWindowState.instance());
        registerAIState("openwindow", OpenWindowState.instance());
        registerAIState("pathfind", PathFindState.instance());
    }

    public void registerAIState(String name, State state) {
        states.put(name.toLowerCase(Locale.ROOT), Objects.requireNonNull(state));
    }

    public void clearAIStateMap() { states.clear(); }
    public State tryGetAIState(String name) { return name == null ? null : states.get(name.toLowerCase(Locale.ROOT)); }
    public State getDefaultState() { return defaultState; }
    public void setDefaultState(State state) { defaultState = Objects.requireNonNull(state); }
    public void setDefaultState() { owner.clearTraversalEvent(0); }

    public String currentName() {
        return switch (owner.nativeTraversalState()) {
            case NativeTraversal.FENCE -> "climbfence";
            case NativeTraversal.WALL -> "climbwall";
            case NativeTraversal.CLIMB_WINDOW -> "climbwindow";
            case NativeTraversal.OPEN_WINDOW -> "openwindow";
            case NativeTraversal.CLOSE_WINDOW -> "closewindow";
            case 8 -> "falling";
            case 9, 10, 12 -> "onground";
            case 11 -> "getup";
            default -> owner.isTraveling() ? "pathfind" : "idle";
        };
    }

    public State current() { return states.getOrDefault(currentName(), defaultState); }
}
