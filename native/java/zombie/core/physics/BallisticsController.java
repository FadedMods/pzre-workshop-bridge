package zombie.core.physics;

import zombie.core.skinnedmodel.model.ModelInstance;
import zombie.iso.Vector3;

/** Muzzle and impact queries used by firearm mixins. */
public class BallisticsController {
    private final float[] ballisticsSpreadData = new float[0];
    private final float[] cachedBallisticsSpreadData = new float[0];
    private int numberOfSpreadData;
    private int numberOfTargets;
    private int numberOfCameraTargets;
    public float calculateMuzzlePosition(Vector3 direction, Vector3 result) {
        new ModelInstance().getAttachmentWorldPosition(null, direction, result);
        return 0f;
    }

    public float getMuzzlePositionAtCharacterPlane(Vector3 direction, Vector3 plane, Vector3 result) {
        return 0f;
    }

    public boolean isTarget(int p0) { return false; }
    public boolean isCameraTarget(int p0) { return false; }
    public int getCachedTargetedBodyPart(int p0) { return 0; }
    public int spreadCount(int p0) { return 0; }

    public float[] getBallisticsSpreadData() { return null; }
    public zombie.iso.Vector3 getMuzzleDirection() { return null; }
    public zombie.iso.Vector3 getMuzzlePosition() { return null; }
    public int getNumberOfSpreadData() { return 0; }
}
