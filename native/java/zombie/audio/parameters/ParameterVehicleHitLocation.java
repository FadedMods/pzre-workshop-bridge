package zombie.audio.parameters;

/** Bridge-provided stock surface for the PZ:RE fork (generated from stock signatures). */
public class ParameterVehicleHitLocation extends zombie.audio.FMODLocalParameter {
    private zombie.audio.parameters.ParameterVehicleHitLocation.HitLocation location;
    public ParameterVehicleHitLocation() { super(null); }
    public float calculateCurrentValue() { return 0; }
    public static zombie.audio.parameters.ParameterVehicleHitLocation.HitLocation calculateLocation(zombie.vehicles.BaseVehicle p0, float p1, float p2, float p3) { return null; }
    public void setLocation(zombie.audio.parameters.ParameterVehicleHitLocation.HitLocation p0) {  }
    public void setCurrentValue(float p0) {  }
    public void startEventInstance(long p0) {  }
    public void stopEventInstance(long p0) {  }
    public enum HitLocation {
        Front, Rear, Side;
        public int getValue() { return 0; }
    }
}
