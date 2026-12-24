package zombie.iso.objects;

/** Bridge-provided stock surface for the PZ:RE fork (generated from stock signatures). */
public class IsoLightSwitch extends zombie.iso.IsoObject {
    public boolean streetLight;
    public IsoLightSwitch() { }
    public boolean getHasBattery() { return false; }
    public float getPower() { return 0; }
    public float getPrimaryB() { return 0; }
    public float getPrimaryG() { return 0; }
    public float getPrimaryR() { return 0; }
    public zombie.core.properties.PropertyContainer getProperties() { return null; }
    public zombie.iso.IsoGridSquare getSquare() { return null; }
    public boolean getUseBattery() { return false; }
    public boolean hasGridPower() { return false; }
    public boolean isActivated() { return false; }

    public boolean hasElectricityAround() { return false; }
}
