package zombie.ai.states;

import zombie.ai.State;

public final class PathFindState extends State {
    private static final PathFindState instance = new PathFindState();
    private PathFindState() { super(false, false, true, true); }
    public static PathFindState instance() { return instance; }
}
