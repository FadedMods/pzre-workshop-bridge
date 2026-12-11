package zombie.core.skinnedmodel.model;

import org.joml.Matrix4f;
import org.joml.Vector3f;
import pzre.bridge.NativeItemModels;
import zombie.inventory.InventoryItem;
import zombie.iso.IsoGridSquare;

/** Static item models staged for the native town render pass. */
public final class ItemModelRenderer {
    public enum RenderStatus { NoModel, Failed, Loading, Ready }

    public float x;
    public float y;
    public float z;
    public final Vector3f angle = new Vector3f();

    private final Matrix4f transform = new Matrix4f();
    private final float[] matrix = new float[16];
    private long ticket;
    private boolean rendered;

    public RenderStatus renderMain(InventoryItem item, IsoGridSquare square, IsoGridSquare depthSquare,
                                   float x, float y, float z, float worldRotation, float heading,
                                   boolean chunkRelative) {
        reset();
        if (item == null)
            return RenderStatus.NoModel;
        if (chunkRelative || !NativeItemModels.inFrame() || square == null || !square.isCurrentWorld() ||
                !Float.isFinite(x) || !Float.isFinite(y) || !Float.isFinite(z) ||
                !Float.isFinite(worldRotation) || !Float.isFinite(heading))
            return RenderStatus.Failed;

        String fullType;
        try {
            fullType = item.getFullType();
        } catch (IllegalStateException staleItem) {
            return RenderStatus.Failed;
        }
        long prepared = NativeItemModels.prepare(fullType, matrix);
        if (prepared == 0)
            return RenderStatus.NoModel;
        if (prepared == -2)
            return RenderStatus.Loading;
        if (prepared < 0)
            return RenderStatus.Failed;

        this.x = x;
        this.y = y;
        this.z = z;
        angle.set(0, Math.max(0, heading), 0);
        transform.set(matrix);
        ticket = prepared;
        return RenderStatus.Ready;
    }

    public void DoRenderToWorld(float x, float y, float z, Vector3f angle) {
        if (ticket == 0)
            return;
        transform.get(matrix);
        if (NativeItemModels.draw(ticket, x, y, z, angle.x, angle.y, angle.z, matrix))
            rendered = true;
    }

    public boolean isRendered() { return rendered; }

    public void reset() {
        ticket = 0;
        rendered = false;
    }
}
