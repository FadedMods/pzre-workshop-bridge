package zombie.popman;

/** Population debug renderer. */
public final class ZombiePopulationRenderer {
    private native void n_render(float zoom, int x, int y, float a, float b, int c, int d);
    private native void n_setWallFollowerStart(int x, int y);
    private native void n_setWallFollowerEnd(int x, int y);
    private native void n_wallFollowerMouseMove(int x, int y);
    private native void n_setDebugOption(String name, String value);
}
