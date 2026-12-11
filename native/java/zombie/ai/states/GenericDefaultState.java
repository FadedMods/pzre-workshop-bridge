package zombie.ai.states;

import zombie.ai.State;

public final class GenericDefaultState extends State {
    private static final GenericDefaultState instance = new GenericDefaultState();
    private GenericDefaultState() { super(false, false, false, false); }
    public static GenericDefaultState instance() { return instance; }
}
