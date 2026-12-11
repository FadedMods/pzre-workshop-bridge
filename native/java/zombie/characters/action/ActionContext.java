package zombie.characters.action;

import pzre.bridge.NativeTraversal;
import zombie.characters.IsoGameCharacter;

public final class ActionContext {
    private final IsoGameCharacter owner;
    private final ActionGroup group = new ActionGroup();

    public ActionContext(IsoGameCharacter owner) { this.owner = owner; }

    public ActionGroup getGroup() { return group; }
    public String getCurrentStateName() { return owner.getStateMachineComponent().currentName(); }
    public ActionState getCurrentState() { return group.findState(getCurrentStateName()); }

    public boolean hasEventOccurred(String name) {
        int kind = kind(name);
        return kind != 0 && owner.nativeTraversalState() == kind;
    }

    public void clearEvent(String name) {
        int kind = kind(name);
        if (kind != 0) owner.clearTraversalEvent(kind);
    }

    public void setCurrentState(ActionState state) {
        if (state == group.findState("idle")) owner.clearTraversalEvent(0);
    }

    private static int kind(String event) {
        if (event == null) return 0;
        return switch (event) {
            case "EventClimbFence" -> NativeTraversal.FENCE;
            case "EventClimbWindow" -> NativeTraversal.CLIMB_WINDOW;
            case "EventOpenWindow" -> NativeTraversal.OPEN_WINDOW;
            case "EventCloseWindow" -> NativeTraversal.CLOSE_WINDOW;
            default -> 0;
        };
    }
}
