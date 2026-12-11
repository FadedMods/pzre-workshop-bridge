package zombie.core.physics;

import zombie.core.skinnedmodel.model.ModelInstance;
import zombie.iso.Vector3;

/** Muzzle and impact queries used by firearm mixins. */
public class BallisticsController {
    public float calculateMuzzlePosition(Vector3 direction, Vector3 result) {
        new ModelInstance().getAttachmentWorldPosition(null, direction, result);
        return 0f;
    }

    public float getMuzzlePositionAtCharacterPlane(Vector3 direction, Vector3 plane, Vector3 result) {
        return 0f;
    }
}
