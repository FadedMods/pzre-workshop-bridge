package zombie.audio.parameters;

/** Bridge-provided stock surface for the PZ:RE fork (generated from stock signatures). */
public class ParameterBulletHitSurface extends zombie.audio.FMODLocalParameter {
    private final zombie.characters.IsoGameCharacter character = null;
    private zombie.audio.parameters.ParameterBulletHitSurface.Material material;
    public ParameterBulletHitSurface(zombie.characters.IsoGameCharacter p0) { super(null); }
    public float calculateCurrentValue() { return 0; }
    public void setMaterial(zombie.audio.parameters.ParameterBulletHitSurface.Material p0) {  }
    public void setCurrentValue(float p0) {  }
    public void startEventInstance(long p0) {  }
    public void stopEventInstance(long p0) {  }
    public enum Material {
        Default, Flesh, Flesh_Hollow, Concrete, Plaster, Stone, Wood, Wood_Solid, Brick, Metal, Metal_Large, Metal_Light, Metal_Solid, Glass, Glass_Light, Glass_Solid, Cinderblock, Plastic, Ceramic, Rubber, Fabric, Carpet, Dirt, Grass, Gravel, Sand, Snow;
    }
}
