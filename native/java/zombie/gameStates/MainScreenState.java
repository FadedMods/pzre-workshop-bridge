package zombie.gameStates;

public final class MainScreenState {
    private static final MainScreenState instance = new MainScreenState();

    public static void finishNativeBackground() {
        instance.renderBackground();
    }

    private void renderBackground() {
        // The native menu has drawn its background when this Java patch target is reached.
    }
}
