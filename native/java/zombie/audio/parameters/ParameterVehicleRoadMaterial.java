package zombie.audio.parameters;

/** Bridge-provided stock surface for the PZ:RE fork (generated from stock signatures). */
public class ParameterVehicleRoadMaterial extends zombie.audio.FMODLocalParameter {
    private final zombie.vehicles.BaseVehicle vehicle = null;
    public ParameterVehicleRoadMaterial(zombie.vehicles.BaseVehicle p0) { super(null); }
    public float calculateCurrentValue() { return 0; }
    public static zombie.audio.parameters.ParameterVehicleRoadMaterial.Material getMaterial(zombie.vehicles.BaseVehicle p0) { return null; }
    public void setCurrentValue(float p0) {  }
    public void startEventInstance(long p0) {  }
    public void stopEventInstance(long p0) {  }
    public enum Material {
        Concrete, Grass, Gravel, Puddle, Snow, Wood, Carpet, Dirt, Sand, Railroad;
    }
}
