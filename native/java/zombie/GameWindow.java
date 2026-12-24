package zombie;

public final class GameWindow {
    private static final zombie.FPSTracking s_fpsTracking = new zombie.FPSTracking();
    public static float averageFPS;
    private GameWindow() {}

    public static volatile Thread gameThread;

    private static void frameStep() { }

    public static void mainThreadStep() {  }

    public static zombie.core.input.Input GameInput;
    public static zombie.input.JoypadManager.Joypad activatedJoyPad;
    public static zombie.gameStates.GameStateMachine states = new zombie.gameStates.GameStateMachine();
    public static boolean isIngameState() { return false; }
}
