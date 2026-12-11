package pzre.bridge;

/** Camera handoff for a complete FPE scene submitted to the fork's Vulkan recorder. */
public final class NativePerspective {
    private NativePerspective() {}

    public static native boolean available();
    public static native boolean uploadScene(long world, long scene, int width, int height, int coverage,
                                              float[] vertices, int[] draws);
    public static native boolean uploadColoredScene(long world, long scene, int width, int height, int coverage,
                                                     float[] vertices, int[] draws);
    static native boolean uploadActorTerrain(long world, long scene, int x, int y, int side, float[] heights);
    public static native boolean uploadTexture(long world, int key, int width, int height, byte[] rgba);
    public static native boolean submit(long world, long scene, float[] camera);
    public static native long recorded(long world, long scene);
    public static native void retire(long world);
}
