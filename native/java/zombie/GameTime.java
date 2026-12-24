package zombie;

import pzre.bridge.NativeActors;
import pzre.bridge.NativeActors.PlayerState;
import pzre.bridge.NativeGameTime;

/** Access to the fork's active simulation speed controls. */
public final class GameTime {
    private static boolean s_fpsTracking;
    private static float averageFPS;
    private static long timeAtLastUpdate;
    public static GameTime instance = new GameTime();

    public static GameTime getInstance() { return instance; }
    public static boolean isGamePaused() {
        try { return NativeGameTime.isPaused(); } catch (UnsatisfiedLinkError ignored) { return false; }
    }
    public float getMultiplier() {
        try { return NativeGameTime.multiplier(); } catch (UnsatisfiedLinkError ignored) { return 1.0f; }
    }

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

    public float getViewDistMax() { return 100f; }

    public float fpsMultiplier = 1.0f;
    public int getDay() { return 9; }
    public int getDayPlusOne() { return 10; }
    public float getMinutesPerDay() { return 60f; }
    public int getMonth() { return 6; }
    public float getMultiplierFromTimeDelta(float p0) { return p0 * 60f; }
    public float getNight() { return 0f; }
    public float getRealworldSecondsSinceLastUpdate() { return 1f / 60f; }
    public int getSkyLightLevel(int p0) { return 15; }
    public float getThirtyFPSMultiplier() { return 0.5f; }
    public float getTimeDelta() { return 1f / 60f; }
    public int getYear() { return 1993; }
    public void setTimeOfDay(float p0) {  }
}
