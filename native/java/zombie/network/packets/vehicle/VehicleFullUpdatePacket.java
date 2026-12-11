package zombie.network.packets.vehicle;

import zombie.core.network.ByteBufferReader;
import zombie.network.IConnection;

/** Full vehicle snapshot packet. */
public class VehicleFullUpdatePacket extends VehiclePacket {
    @Override public void parse(ByteBufferReader reader, IConnection connection) {}
}
