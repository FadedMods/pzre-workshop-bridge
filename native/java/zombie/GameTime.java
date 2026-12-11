package zombie;

import pzre.bridge.NativeActors;
import pzre.bridge.NativeActors.PlayerState;
import pzre.bridge.NativeGameTime;

/** Access to the fork's active simulation speed controls. */
public final class GameTime {
    public static GameTime instance = new GameTime();

    public static GameTime getInstance() { return instance; }
    public static boolean isGamePaused() { return NativeGameTime.isPaused(); }
    public float getMultiplier() { return NativeGameTime.multiplier(); }

    public double getWorldAgeHours() { return clock().worldAgeHours(); }
    public float getTimeOfDay() { return clock().timeOfDay(); }
    public int getHour() { return (int) getTimeOfDay(); }

    public int getMinutes() {
        float time = getTimeOfDay();
        return (int) ((time - (int) time) * 60.f);
    }

    private static PlayerState clock() {
        PlayerState state = NativeActors.localPlayer();
        if (state == null || !Double.isFinite(state.worldAgeHours()))
            throw new IllegalStateException("The native game clock is unavailable before the world loads");
        return state;
    }
}
