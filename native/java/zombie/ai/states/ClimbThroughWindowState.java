package zombie.ai.states;

import zombie.ai.State;

public final class ClimbThroughWindowState extends State {
    private static final ClimbThroughWindowState instance = new ClimbThroughWindowState();
    private ClimbThroughWindowState() { super(true, false, true, true); }
    public static ClimbThroughWindowState instance() { return instance; }
}
