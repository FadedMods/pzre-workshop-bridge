package zombie.core.network;

import java.nio.ByteBuffer;
import java.nio.charset.StandardCharsets;

/** Reader for stock Java packet payloads provided to the compatibility layer. */
public final class ByteBufferReader {
    public final ByteBuffer bb;

    public ByteBufferReader(ByteBuffer buffer) { bb = buffer; }

    public boolean getBoolean() { return getByte() != 0; }
    public byte getByte() { return bb.get(); }
    public char getChar() { return bb.getChar(); }
    public double getDouble() { return bb.getDouble(); }
    public float getFloat() { return bb.getFloat(); }
    public int getInt() { return bb.getInt(); }
    public long getLong() { return bb.getLong(); }
    public short getShort() { return bb.getShort(); }

    public String getUTF() {
        byte[] bytes = new byte[getShort()];
        get(bytes);
        return new String(bytes, StandardCharsets.UTF_8);
    }

    public <E extends Enum<E>> E getEnum(Class<E> type) {
        return type.getEnumConstants()[Byte.toUnsignedInt(getByte())];
    }

    public void position(int value) { bb.position(value); }
    public int position() { return bb.position(); }
    public void flip() { bb.flip(); }
    public void clear() { bb.clear(); }
    public void put(byte[] bytes, int offset, int length) { bb.put(bytes, offset, length); }
    public int limit() { return bb.limit(); }
    public void put(ByteBuffer source) { bb.put(source); }
    public void rewind() { bb.rewind(); }
    public int capacity() { return bb.capacity(); }
    public byte[] array() { return bb.array(); }
    public int remaining() { return bb.remaining(); }
    public void get(byte[] bytes) { bb.get(bytes); }
    public void get(byte[] bytes, int offset, int length) { bb.get(bytes, offset, length); }
    public void mark() { bb.mark(); }
    public void reset() { bb.reset(); }
}
