package zombie.iso.fboRenderChunk;

import java.util.ArrayList;
import java.util.HashMap;
import java.util.HashSet;
import java.util.Stack;
import zombie.core.textures.Texture;
import zombie.core.textures.TextureFBO;
import zombie.iso.IsoChunk;

/** Bridge-provided stock render-chunk manager for the PZ:RE fork. */
public final class FBORenderChunkManager {
    public static FBORenderChunkManager instance = new FBORenderChunkManager();
    final HashMap<Integer, ArrayList<FBORenderChunk>> sizeChunkStore = new HashMap<>();
    final Stack<FBORenderChunk> toRecycle = new Stack<>();
    public final HashSet<IsoChunk> chunkFullMap = new HashSet<>();
    public final HashMap<Integer, FBORenderChunk> chunks = new HashMap<>();
    public final ArrayList<FBORenderChunk> toRenderThisFrame = new ArrayList<>();
    private final ArrayList<FBORenderChunk> tempRenderChunks = new ArrayList<>();
    public FBORenderChunk renderThreadCurrent;
    int rcIndex;
    float yoff;
    float xoff;
    boolean caching;
    public FBORenderChunk renderChunk;
    public Texture combinedTexture;
    public Texture combinedDepthTexture;
    private TextureFBO combinedFbo;

    public FBORenderChunkManager() {
        instance = this;
    }

    public void clearCache() {  }
    public void recycle() {  }
}
