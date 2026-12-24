package zombie.network.fields.hit;

import zombie.iso.IsoMovingObject;

/** One object considered by a weapon attack. */
public class HitInfo {
    public final IsoMovingObject object;

    public HitInfo(IsoMovingObject object) { this.object = object; }

    public int chance;
    public float distSq;
    public float x;
    public float y;
    public float z;
    public zombie.iso.IsoMovingObject getObject() { return null; }
    public zombie.network.fields.hit.HitInfo init(zombie.iso.IsoMovingObject p0, float p1, float p2, float p3, float p4, float p5) { return null; }
}
