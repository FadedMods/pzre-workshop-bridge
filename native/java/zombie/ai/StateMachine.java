package zombie.ai;

/** Bridge-provided stock surface for the PZ:RE fork (generated from stock signatures). */
public class StateMachine {
    private final java.util.List<zombie.ai.StateMachine.SubstateSlot> subStates = new java.util.ArrayList<>();
    private zombie.ai.State currentState;
    public StateMachine() { }
    public zombie.ai.State getCurrent() { return null; }
    public boolean isSubstate(zombie.ai.State p0) { return false; }
    public static class SubstateSlot {
        public SubstateSlot() { }
        public zombie.ai.State getState() { return null; }
        public boolean isEmpty() { return false; }
    }

    public zombie.UpdateSchedulerSimulationLevel getMinimumSimulationLevel() { return null; }
}
