package zombie.iso.fboRenderChunk;

import zombie.iso.IsoChunk;

/** Stock chunk visibility handle backed by the fork's town render bounds. */
public final class FBORenderLevels {
    private final IsoChunk chunk;
    private final int player;

    public FBORenderLevels(IsoChunk chunk, int player) {
        this.chunk = chunk;
        this.player = player;
    }

    public IsoChunk getChunk() {
        return chunk;
    }

    public boolean isOnScreen(int level) {
        return level == 0 && chunk.isVisibleToPlayer(player);
    }

    public void invalidateLevel(int p0, long p1) {  }
    public void invalidateAll(long p0) {  }

    public int getPlayerIndex() { return 0; }
}
