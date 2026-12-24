package zombie.iso;

import pzre.bridge.NativeActors;
import zombie.characters.IsoGameCharacter;

/** Chunk window kept loaded around a moving character. */
public final class IsoChunkMap {
    public static int chunkGridWidth = 13;
    public static int chunkWidthInTiles = IsoChunk.SIZE;
    public boolean ignore;

    public static void ProcessChunkPos(IsoGameCharacter character) {}

    public IsoChunk getChunkForGridSquare(int x, int y) {
        IsoCell cell = IsoCell.getInstance();
        return cell == null ? null : cell.getChunkForGridSquare(x, y, 0);
    }

    private int centerTileX() {
        var player = NativeActors.localPlayer();
        return player == null ? 0 : ((int) Math.floor(player.x()) / IsoChunk.SIZE) * IsoChunk.SIZE;
    }

    private int centerTileY() {
        var player = NativeActors.localPlayer();
        return player == null ? 0 : ((int) Math.floor(player.y()) / IsoChunk.SIZE) * IsoChunk.SIZE;
    }

    public int getWorldXMinTiles() { return centerTileX() - (chunkGridWidth / 2) * IsoChunk.SIZE; }
    public int getWorldXMaxTiles() { return centerTileX() + (chunkGridWidth / 2 + 1) * IsoChunk.SIZE; }
    public int getWorldYMinTiles() { return centerTileY() - (chunkGridWidth / 2) * IsoChunk.SIZE; }
    public int getWorldYMaxTiles() { return centerTileY() + (chunkGridWidth / 2 + 1) * IsoChunk.SIZE; }
}
