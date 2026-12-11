package pzre.bridge;

import java.io.IOException;
import java.nio.ByteBuffer;
import java.nio.charset.StandardCharsets;

final class Cbor {
    private final ByteBuffer data;

    Cbor(ByteBuffer data) {
        this.data = data;
    }

    int read(int type) throws IOException {
        int initial = Byte.toUnsignedInt(data.get());
        expect(initial >>> 5 == type);
        int value = switch (initial & 31) {
            case 24 -> Byte.toUnsignedInt(data.get());
            case 25 -> Short.toUnsignedInt(data.getShort());
            case 26 -> data.getInt();
            case 27, 28, 29, 30, 31 -> -1;
            default -> initial & 31;
        };
        expect(value >= 0);
        return value;
    }

    String text(int length) throws IOException {
        expect(read(3) == length && length <= data.remaining());
        byte[] text = new byte[length];
        data.get(text);
        return new String(text, StandardCharsets.UTF_8);
    }

    void text(String expected) throws IOException {
        expect(expected.equals(text(expected.length())));
    }

    void skip(int count) throws IOException {
        expect(count <= data.remaining());
        data.position(data.position() + count);
    }

    private static void expect(boolean condition) throws IOException {
        if (!condition) throw new IOException("Invalid CBOR asset value");
    }
}
