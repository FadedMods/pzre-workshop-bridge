package pzre.bridge;

public final class NativeTileProperties {
    private NativeTileProperties() {}
    public static native String[] read(String tileName);
}
