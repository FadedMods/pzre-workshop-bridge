package zombie.popman;

import java.nio.ByteBuffer;

/** Multiplayer population debug record. */
public final class MPDebugInfo {
    private static native boolean n_hasData(boolean request);
    private static native void n_requestData();
    private static native int n_getLoadedCellsCount();
    private static native int n_getLoadedCellsData(int index, ByteBuffer buffer);
    private static native int n_getLoadedAreasCount();
    private static native int n_getLoadedAreasData(int index, ByteBuffer buffer);
    private static native int n_getRepopEventCount();
    private static native int n_getRepopEventData(int index, ByteBuffer buffer);
}
