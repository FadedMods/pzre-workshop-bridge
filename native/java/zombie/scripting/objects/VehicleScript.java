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

    public static class Anim {
        public Anim() { }
    }

    public static class Container {
        public Container() { }
    }

    public static class Door {
        public Door() { }
    }

    public static class Model {
        public Model() { }
    
        public org.joml.Vector3f getOffset() { return null; }
        public org.joml.Vector3f getRotate() { return null; }
}

    public static class Part {
        public Part() { }
    }

    public static class Window {
        public Window() { }
    }

    public static class Wheel {
        public Wheel() { }
    
        public boolean front;
        public org.joml.Vector3f offset;
        public float radius;
        public float width;
}

    public org.joml.Vector3f getExtents() { return null; }
    public zombie.scripting.objects.VehicleScript.Model getModel() { return null; }
    public float getModelScale() { return 0; }
    public zombie.scripting.objects.VehicleScript.Wheel getWheel(int p0) { return null; }
    public int getWheelCount() { return 0; }
}
