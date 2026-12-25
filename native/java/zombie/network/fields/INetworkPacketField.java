package zombie.network.fields;

import zombie.core.network.ByteBufferReader;
import zombie.core.network.ByteBufferWriter;
import zombie.network.IConnection;

public interface INetworkPacketField {
    short INVALID_ID = -1;

    void parse(ByteBufferReader reader, IConnection connection);
    void write(ByteBufferWriter writer);
    default int getPacketSizeBytes() { return 0; }
    default boolean isConsistent(IConnection connection) { return true; }
}
