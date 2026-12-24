package zombie.gameStates;

/** Bridge-provided stock surface for the PZ:RE fork (generated from stock signatures). */
public class GameStateMachine {
    public zombie.gameStates.GameState current;
    public GameStateMachine() { }
    public enum StateAction {
        Continue, Remain, Yield;
    }
}
