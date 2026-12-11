package pzre.bridge;

/** PZ: RE item definitions, available during a Mod's startup callback. */
public final class Game {
    private Game() {}

    public static native double getItemWeight(String id);
    public static native void setItemWeight(String id, double weight);
    public static native boolean hasItem(String id);
    public static native String resolveItemName(String id);
    public static native String itemModuleName(String id);
    public static native String itemTypeName(String id);
    public static native String[] getItemNames();
    static native void finishItemEdits(boolean commit);
}
