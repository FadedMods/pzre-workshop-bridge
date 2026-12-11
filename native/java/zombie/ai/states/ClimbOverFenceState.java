package zombie.ai.states;

import zombie.ai.State;

public final class ClimbOverFenceState extends State {
    private static final ClimbOverFenceState instance = new ClimbOverFenceState();
    private ClimbOverFenceState() { super(true, false, true, true); }
    public static ClimbOverFenceState instance() { return instance; }
}
