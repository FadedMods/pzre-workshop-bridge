package zombie.network.fields.vehicle;

import zombie.core.network.ByteBufferReader;
import zombie.core.network.ByteBufferWriter;
import zombie.network.IConnection;
import zombie.network.fields.INetworkPacketField;
import zombie.vehicles.BaseVehicle;

public abstract class VehicleField implements INetworkPacketField {
    protected final VehicleID vehicleID;

    protected VehicleField(VehicleID vehicleID) {
        this.vehicleID = vehicleID;
    }

    protected BaseVehicle getVehicle() {
        return null;
    }

    @Override
    public void parse(ByteBufferReader reader, IConnection connection) {}

    @Override
    public void write(ByteBufferWriter writer) {}
}
