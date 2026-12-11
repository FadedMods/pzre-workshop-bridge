package zombie.characters.action;

/** Target declared in an action state transition. */
public final class ActionTransition {
    private final String target;

    ActionTransition(String target) { this.target = target; }

    public String getTransitionTo() { return target; }
}
