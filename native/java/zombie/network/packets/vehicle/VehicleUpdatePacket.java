package zombie.network.packets.vehicle;

import zombie.core.network.ByteBufferReader;
import zombie.iso.IsoCell;
import zombie.network.IConnection;
import zombie.vehicles.BaseVehicle;

/** Per-tick vehicle state packet. */
public class VehicleUpdatePacket extends VehiclePacket {
    @Override public void parse(ByteBufferReader reader, IConnection connection) {
        IsoCell cell = IsoCell.getInstance();
        if (cell == null) return;
        for (BaseVehicle vehicle : cell.getVehicles())
            vehicle.isKeyboardControlled();
    }
}
