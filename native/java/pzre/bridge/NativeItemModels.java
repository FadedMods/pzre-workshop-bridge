package pzre.bridge;

/** Native item-model commands scoped to the current town render pass. */
public final class NativeItemModels {
    private NativeItemModels() {}

    /** Returns a frame ticket or the status 0 for no model, -1 for failure, or -2 for loading. */
    public static native long prepare(String fullType, float[] initialTransform);

    public static native boolean draw(long ticket, float x, float y, float z, float angleX,
                                      float angleY, float angleZ, float[] transform);

    public static native boolean inFrame();
}
