package zombie.audio.parameters;

/** Bridge-provided stock surface for the PZ:RE fork (generated from stock signatures). */
public class ParameterMeleeHitSurface extends zombie.audio.FMODLocalParameter {
    private final zombie.characters.IsoGameCharacter character = null;
    private zombie.audio.parameters.ParameterMeleeHitSurface.Material material;
    public ParameterMeleeHitSurface(zombie.characters.IsoGameCharacter p0) { super(null); }
    public float calculateCurrentValue() { return 0; }
    public void setMaterial(zombie.audio.parameters.ParameterMeleeHitSurface.Material p0) {  }
    public static zombie.audio.parameters.ParameterMeleeHitSurface.Material getMaterialFromString(java.lang.String p0) { return null; }
    public void setCurrentValue(float p0) {  }
    public void startEventInstance(long p0) {  }
    public void stopEventInstance(long p0) {  }
    public enum Material {
        Default, Body, Fabric, Glass, Head, Metal, Plastic, Stone, Wood, GarageDoor, MetalDoor, MetalGate, PrisonMetalDoor, SlidingGlassDoor, WoodDoor, WoodGate, Tree;
    }
}
