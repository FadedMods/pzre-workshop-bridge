package zombie.basements;

import zombie.iso.IsoChunk;

/** Stock basement lifecycle the Faded Depths mixin observes. */
public final class Basements {
    public static void beforeLoadMetaGrid() {}

    public static void afterLoadMetaGrid() {}

    public static void onNewChunkLoaded(IsoChunk chunk) {}
}
