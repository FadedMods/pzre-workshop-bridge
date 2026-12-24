package zombie.ui;

/** Bridge-provided stock game-speed controls for the PZ:RE fork. */
public final class SpeedControls extends UIElement {
    public static SpeedControls instance = new SpeedControls();
    public static final int PauseSpeed = 0;
    public static final int PlaySpeed = 1;
    public static final int FastForwardSpeed = 2;
    public static final int FasterForwardSpeed = 3;
    public static final int WaitSpeed = 4;

    private int currentSpeed = PlaySpeed;
    private int speedBeforePause = PlaySpeed;

    public SpeedControls() {
        instance = this;
    }

    public void ButtonClicked(String name) { }
    public int getCurrentGameSpeed() { return currentSpeed; }
    public void SetCorrectIconStates() { }
    public void Pause() {
        if (currentSpeed != PauseSpeed) {
            speedBeforePause = currentSpeed;
            currentSpeed = PauseSpeed;
        }
    }
    public void SetCurrentGameSpeed(int speed) { currentSpeed = speed; }
    public Boolean onMouseMove(double x, double y) { return false; }
    public void onMouseMoveOutside(double x, double y) { }
    @Override public void render() { }
    @Override public void update() { }
    public void stepForward() { }
    public boolean isPaused() { return currentSpeed == PauseSpeed; }
}
