package zombie.core.physics;

import zombie.iso.IsoCell;

/** World physics step carriage mods observe. */
public final class WorldSimulation {
    public static final WorldSimulation instance = new WorldSimulation();

    public void destroy() {}

    public void updateVehiclePhysics() {
        IsoCell cell = IsoCell.getInstance();
        if (cell != null)
            cell.getVehicles();
    }

    public void update() {  }
}
