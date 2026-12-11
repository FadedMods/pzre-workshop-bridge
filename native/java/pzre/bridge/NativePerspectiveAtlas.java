package pzre.bridge;

/** Read-only access to the installed fork's town sprite atlas. */
public final class NativePerspectiveAtlas {
    private NativePerspectiveAtlas() {}

    /**
     * Page ID, atlas x and y, trimmed width and height, page width and height,
     * signed trim x and y, and the original width and height.
     */
    public static native int[] region(int spriteId);

    /** Encoded PNG for a native page, or null when the page is unavailable. */
    public static native byte[] png(int pageId);

    /** Loose media in the active stock and Workshop layer order. */
    public static native String mediaPath(String name);
}
