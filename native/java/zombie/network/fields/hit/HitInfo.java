package zombie.network.fields.hit;

import zombie.iso.IsoMovingObject;

/** One object considered by a weapon attack. */
public class HitInfo {
    public final IsoMovingObject object;

    public HitInfo(IsoMovingObject object) { this.object = object; }
}
