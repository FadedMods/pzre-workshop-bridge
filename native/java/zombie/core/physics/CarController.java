package zombie.core.physics;

import zombie.vehicles.BaseVehicle;

/** Per-vehicle physics controller used by carriage and tow mods. */
public final class CarController {
    public final BaseVehicle vehicle;

    public CarController(BaseVehicle vehicle) { this.vehicle = vehicle; }

    public void update() {}

    public void updateTrailer() {}
}
