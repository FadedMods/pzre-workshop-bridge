package zombie.network.fields.vehicle;

import zombie.core.network.ByteBufferReader;
import zombie.network.IConnection;

public class VehiclePassengers extends VehicleField {
    public VehiclePassengers() {
        super(null);
    }

    public VehiclePassengers(VehicleID vehicleID) {
        super(vehicleID);
    }

    @Override
    public void parse(ByteBufferReader reader, IConnection connection) {}
}
