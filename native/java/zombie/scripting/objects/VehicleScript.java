package zombie.scripting.objects;

/** Vehicle script settings read from the fork's active vehicle definition. */
public final class VehicleScript {
    private final String fullName;
    private final float wheelFriction;
    private final float suspensionDamping;
    private final float suspensionCompression;

    private VehicleScript(String fullName, float wheelFriction, float suspensionDamping, float suspensionCompression) {
        this.fullName = fullName;
        this.wheelFriction = wheelFriction;
        this.suspensionDamping = suspensionDamping;
        this.suspensionCompression = suspensionCompression;
    }

    public String getFullName() { return fullName; }
    public float getWheelFriction() { return wheelFriction; }
    public float getSuspensionDamping() { return suspensionDamping; }
    public float getSuspensionCompression() { return suspensionCompression; }
}
