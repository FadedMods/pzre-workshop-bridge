import java.io.IOException;
import java.nio.BufferOverflowException;
import java.nio.ByteBuffer;
import java.nio.ByteOrder;
import java.util.Arrays;
import java.util.HexFormat;
import java.util.List;
import pzre.bridge.NativeActors;
import pzre.bridge.VehiclePassengerDelta;
import zombie.core.network.ByteBufferReader;

public final class StockVehiclePassengerDeltaTest {
    private static final HexFormat HEX = HexFormat.of();
    // Produced by the installed Build 42.23.0-RC2 VehicleUpdatePacket.write.
    private static final byte[] TWO_SEATS = HEX.parseHex("123445fc14004636ff003e800000400000040102ffffff");
    private static final byte[] SIX_SEATS = HEX.parseHex("123445fc14004636ff003e8000004000000c0102ffff03d7ffffffffffffff");

    public static void main(String[] args) throws IOException {
        var twoSeats = new VehiclePassengerDelta((short) 0x1234, 8066.5f, 11711.75f, 0.25f,
            List.of((short) 258, VehiclePassengerDelta.EMPTY_SEAT));
        var nativeVehicle = new NativeActors.VehicleData(0x12345678, 8066.5f, 11711.75f, 0f, 6,
            List.of(17, 0, 29, 0, 0, 0, 0, 0));
        var sixSeats = VehiclePassengerDelta.fromNativeVehicle((short) 0x1234, 0.25f, nativeVehicle,
            actor -> switch (actor) {
                case 17 -> (short) 258;
                case 29 -> (short) 983;
                default -> null;
            });
        verify(twoSeats, TWO_SEATS);
        verify(sixSeats, SIX_SEATS);

        byte[] mixedFlags = SIX_SEATS.clone();
        mixedFlags[15] = 2;
        rejected(mixedFlags);
        byte[] oddLength = SIX_SEATS.clone();
        oddLength[17] = 11;
        rejected(oddLength);
        byte[] negativeLength = SIX_SEATS.clone();
        negativeLength[16] = (byte) 0xff;
        rejected(negativeLength);
        byte[] unassignedVehicle = SIX_SEATS.clone();
        unassignedVehicle[0] = (byte) 0xff;
        unassignedVehicle[1] = (byte) 0xff;
        rejected(unassignedVehicle);
        byte[] invalidPosition = SIX_SEATS.clone();
        ByteBuffer.wrap(invalidPosition).putFloat(Short.BYTES, Float.NaN);
        rejected(invalidPosition);
        byte[] wrongTerminator = SIX_SEATS.clone();
        wrongTerminator[wrongTerminator.length - 1] = 0;
        rejected(wrongTerminator);
        for (int length = 0; length < SIX_SEATS.length; length++)
            rejected(Arrays.copyOf(SIX_SEATS, length));

        try {
            VehiclePassengerDelta.fromNativeVehicle((short) 0x1234, 0.25f, nativeVehicle, ignored -> null);
            throw new AssertionError("A native actor ID was silently treated as a stock peer ID");
        } catch (IllegalArgumentException expected) {
            // Every occupied seat must resolve through the transport's player roster.
        }
        ByteBuffer tooSmall = ByteBuffer.allocate(TWO_SEATS.length - 1);
        try {
            twoSeats.write(tooSmall);
            throw new AssertionError("The writer accepted an undersized buffer");
        } catch (BufferOverflowException expected) {
            if (tooSmall.position() != 0 || !Arrays.equals(tooSmall.array(), new byte[TWO_SEATS.length - 1]))
                throw new AssertionError("A failed write changed the buffer");
        }
        System.out.println("Stock vehicle passenger delta matches both installed Build 42 packet captures");
    }

    private static void verify(VehiclePassengerDelta packet, byte[] stockBytes) throws IOException {
        ByteBuffer buffer = ByteBuffer.allocate(stockBytes.length + 2).order(ByteOrder.LITTLE_ENDIAN);
        buffer.put((byte) 71);
        packet.write(buffer);
        buffer.put((byte) 92).flip().position(1);
        if (!Arrays.equals(Arrays.copyOfRange(buffer.array(), 1, buffer.limit() - 1), stockBytes))
            throw new AssertionError("Encoded bytes differ from the stock vehicle writer");
        if (!packet.equals(VehiclePassengerDelta.read(new ByteBufferReader(buffer))) || buffer.get() != 92)
            throw new AssertionError("Decoding did not preserve the following packet boundary");
    }

    private static void rejected(byte[] bytes) {
        ByteBuffer buffer = ByteBuffer.allocate(bytes.length + 1);
        buffer.put((byte) 37).put(bytes).flip().position(1);
        try {
            VehiclePassengerDelta.read(new ByteBufferReader(buffer));
            throw new AssertionError("Unsupported vehicle packet was accepted");
        } catch (IOException expected) {
            if (buffer.position() != 1)
                throw new AssertionError("The decoder advanced an unsupported packet");
        }
    }
}
