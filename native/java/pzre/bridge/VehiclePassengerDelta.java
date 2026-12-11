package pzre.bridge;

import java.io.IOException;
import java.nio.BufferOverflowException;
import java.nio.ByteBuffer;
import java.nio.ByteOrder;
import java.util.ArrayList;
import java.util.List;
import java.util.function.IntFunction;
import zombie.core.network.ByteBufferReader;

/** The stock Build 42 passenger-only VehicleUpdatePacket payload. */
public record VehiclePassengerDelta(short vehicleId, float x, float y, float physicsHeight, List<Short> passengers) {
    public static final short EMPTY_SEAT = -1;
    private static final short PASSENGER_FLAGS = 0x4000;
    private static final int HEADER_BYTES = Short.BYTES * 3 + Float.BYTES * 3;
    private static final int END_OF_PAYLOAD = 0xff;

    public VehiclePassengerDelta {
        if (vehicleId < 0 || !Float.isFinite(x) || !Float.isFinite(y) || !Float.isFinite(physicsHeight))
            throw new IllegalArgumentException("A vehicle update requires an assigned ID and finite coordinates");
        passengers = List.copyOf(passengers);
        if (passengers.size() > Short.MAX_VALUE / Short.BYTES)
            throw new IllegalArgumentException("The passenger field does not fit the stock packet length");
    }

    /** Captures authoritative occupants. The transport resolves each native seat token to a stock peer ID. */
    public static VehiclePassengerDelta fromNativeVehicle(short vehicleId, float physicsHeight,
            NativeActors.VehicleData vehicle, IntFunction<Short> stockPeerIdForSeatToken) {
        var occupants = new ArrayList<Short>(vehicle.passengerCount());
        for (int seat = 0; seat < vehicle.passengerCount(); seat++) {
            int seatToken = vehicle.occupantIds().get(seat);
            if (seatToken == 0) {
                occupants.add(EMPTY_SEAT);
                continue;
            }
            Short peer = stockPeerIdForSeatToken.apply(seatToken);
            if (peer == null || peer == EMPTY_SEAT)
                throw new IllegalArgumentException("No stock online ID for native seat token " + seatToken);
            occupants.add(peer);
        }
        return new VehiclePassengerDelta(vehicleId, vehicle.x(), vehicle.y(), physicsHeight, occupants);
    }

    /** Reads one packet and advances the caller only after the complete passenger field is validated. */
    public static VehiclePassengerDelta read(ByteBufferReader source) throws IOException {
        ByteBuffer packet = source.bb.duplicate().order(ByteOrder.BIG_ENDIAN);
        if (packet.remaining() < HEADER_BYTES + Byte.BYTES)
            throw new IOException("Incomplete stock vehicle update header");

        short id = packet.getShort();
        float x = packet.getFloat();
        float y = packet.getFloat();
        float height = packet.getFloat();
        short flags = packet.getShort();
        if (flags != PASSENGER_FLAGS)
            throw new IOException("Unsupported stock vehicle update flags " + Short.toUnsignedInt(flags));

        int passengerBytes = packet.getShort();
        if (passengerBytes < 0 || passengerBytes % Short.BYTES != 0 ||
                packet.remaining() < passengerBytes + Byte.BYTES)
            throw new IOException("Invalid stock vehicle passenger field length");

        var seats = new ArrayList<Short>(passengerBytes / Short.BYTES);
        for (int offset = 0; offset < passengerBytes; offset += Short.BYTES)
            seats.add(packet.getShort());
        if (Byte.toUnsignedInt(packet.get()) != END_OF_PAYLOAD)
            throw new IOException("Invalid stock vehicle update terminator");

        final VehiclePassengerDelta update;
        try {
            update = new VehiclePassengerDelta(id, x, y, height, seats);
        } catch (IllegalArgumentException malformed) {
            throw new IOException("Invalid stock vehicle update position or ID", malformed);
        }
        source.position(packet.position());
        return update;
    }

    public void write(ByteBuffer destination) {
        int passengerBytes = passengers.size() * Short.BYTES;
        if (destination.remaining() < HEADER_BYTES + passengerBytes + Byte.BYTES)
            throw new BufferOverflowException();

        ByteBuffer packet = destination.duplicate().order(ByteOrder.BIG_ENDIAN);
        packet.putShort(vehicleId).putFloat(x).putFloat(y).putFloat(physicsHeight);
        packet.putShort(PASSENGER_FLAGS).putShort((short) passengerBytes);
        for (short passenger : passengers)
            packet.putShort(passenger);
        packet.put((byte) END_OF_PAYLOAD);
        destination.position(packet.position());
    }
}
