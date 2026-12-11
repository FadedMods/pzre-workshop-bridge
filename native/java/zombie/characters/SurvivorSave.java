package zombie.characters;

import java.io.ByteArrayInputStream;
import java.io.ByteArrayOutputStream;
import java.io.DataInputStream;
import java.io.DataOutputStream;
import java.io.IOException;
import java.nio.BufferOverflowException;
import java.nio.ByteBuffer;
import java.nio.ByteOrder;
import pzre.bridge.NativeSurvivors;
import zombie.iso.IsoObject;

/** Binary snapshot carried by the stock IsoSurvivor save envelope. */
final class SurvivorSave {
    private static final int MAGIC = 0x505a5245;
    private static final int VERSION = 1;
    private static final int LIMIT = 8 * 1024 * 1024;
    private static final int HEADER_BYTES = 2 * Integer.BYTES;
    private static final int OBJECT_BYTES = 2;

    record Data(NativeSurvivors.State body, Descriptor identity, byte[] nativeState, byte[] equipment, byte[] modData) {}

    record Descriptor(int id, String forename, String surname, String voice, boolean female, boolean dead,
                      float bravery, float aggression, float compassion, float friendliness, float loner) {
        static Descriptor from(SurvivorDesc descriptor) {
            return new Descriptor(descriptor.getID(), descriptor.getForename(), descriptor.getSurname(),
                    descriptor.getVoicePrefix(), descriptor.isFemale(), descriptor.isDead(), descriptor.getBravery(),
                    descriptor.getAggressiveness(), descriptor.getCompassion(), descriptor.getFriendliness(),
                    descriptor.getLoner());
        }

        void apply(SurvivorDesc descriptor) {
            descriptor.setID(id);
            descriptor.setForename(forename);
            descriptor.setSurname(surname);
            descriptor.setVoicePrefix(voice);
            descriptor.setFemale(female);
            descriptor.setDead(dead);
            descriptor.setBravery(bravery);
            descriptor.setAggressiveness(aggression);
            descriptor.setCompassion(compassion);
            descriptor.setFriendliness(friendliness);
            descriptor.setLoner(loner);
        }

        void write(DataOutputStream out) throws IOException {
            out.writeInt(id);
            writeName(out, forename);
            writeName(out, surname);
            writeName(out, voice);
            out.writeBoolean(female);
            out.writeBoolean(dead);
            out.writeFloat(bravery);
            out.writeFloat(aggression);
            out.writeFloat(compassion);
            out.writeFloat(friendliness);
            out.writeFloat(loner);
        }

        static Descriptor read(DataInputStream bytes) throws IOException {
            return new Descriptor(bytes.readInt(), readName(bytes), readName(bytes), readName(bytes),
                    bytes.readBoolean(), bytes.readBoolean(), finite(bytes.readFloat()), finite(bytes.readFloat()),
                    finite(bytes.readFloat()), finite(bytes.readFloat()), finite(bytes.readFloat()));
        }
    }

    private SurvivorSave() {}

    static void write(ByteBuffer buffer, String object, Data data) throws IOException {
        if (data.nativeState().length > LIMIT || data.equipment().length > LIMIT || data.modData().length > LIMIT)
            throw new IOException("Survivor state exceeds the saved actor limit");
        var encoded = new ByteArrayOutputStream();
        try (var out = new DataOutputStream(encoded)) {
            out.writeShort(VERSION);
            var state = data.body();
            out.writeFloat(state.x());
            out.writeFloat(state.y());
            out.writeFloat(state.z());
            out.writeFloat(state.forwardX());
            out.writeFloat(state.forwardY());
            out.writeFloat(state.health());
            out.writeFloat(state.endurance());
            out.writeBoolean(state.dead());
            data.identity().write(out);
            writeBytes(out, data.nativeState());
            writeBytes(out, data.equipment());
            writeBytes(out, data.modData());
        }
        int total = OBJECT_BYTES + HEADER_BYTES + encoded.size();
        if (total > LIMIT)
            throw new IOException("Survivor state exceeds the saved actor limit");
        if (buffer.remaining() < total)
            throw new BufferOverflowException();
        var output = buffer.duplicate().order(ByteOrder.BIG_ENDIAN);
        output.put((byte) 1).put(IsoObject.factoryGetClassID(object));
        output.putInt(MAGIC).putInt(encoded.size()).put(encoded.toByteArray());
        buffer.position(output.position());
    }

    static Data read(ByteBuffer source) throws IOException {
        source.order(ByteOrder.BIG_ENDIAN);
        if (source.remaining() < HEADER_BYTES || source.getInt() != MAGIC)
            throw new IOException("The survivor snapshot uses a different save format");
        int length = source.getInt();
        if (length <= 0 || length > LIMIT - HEADER_BYTES - OBJECT_BYTES || length > source.remaining())
            throw new IOException("Invalid survivor snapshot length");
        byte[] payload = new byte[length];
        source.get(payload);
        try (var bytes = new DataInputStream(new ByteArrayInputStream(payload))) {
            if (bytes.readUnsignedShort() != VERSION)
                throw new IOException("Unsupported survivor snapshot version");
            float x = finite(bytes.readFloat());
            float y = finite(bytes.readFloat());
            float z = finite(bytes.readFloat());
            float dx = finite(bytes.readFloat());
            float dy = finite(bytes.readFloat());
            float health = finite(bytes.readFloat());
            float energy = finite(bytes.readFloat());
            boolean dead = bytes.readBoolean();
            if (z < -32f || z >= 32f || Math.abs(dx) > 1.01f || Math.abs(dy) > 1.01f ||
                    health < 0f || health > 1f || energy < 0f || energy > 1f)
                throw new IOException("Invalid survivor position or vitality");
            var state = new NativeSurvivors.State(x, y, z, dx, dy, health, energy, false, dead);
            var identity = Descriptor.read(bytes);
            var nativeState = readBytes(bytes);
            var equipment = readBytes(bytes);
            var modData = readBytes(bytes);
            if (nativeState.length == 0 || modData.length == 0 || bytes.available() != 0)
                throw new IOException("Invalid survivor snapshot fields");
            return new Data(state, identity, nativeState, equipment, modData);
        }
    }

    private static void writeBytes(DataOutputStream out, byte[] value) throws IOException {
        out.writeInt(value.length);
        out.write(value);
    }

    private static byte[] readBytes(DataInputStream in) throws IOException {
        int length = in.readInt();
        if (length < 0 || length > in.available())
            throw new IOException("Invalid native actor field length");
        return in.readNBytes(length);
    }

    private static void writeName(DataOutputStream out, String value) throws IOException {
        out.writeBoolean(value != null);
        if (value != null) out.writeUTF(value);
    }

    private static String readName(DataInputStream in) throws IOException {
        return in.readBoolean() ? in.readUTF() : null;
    }

    private static float finite(float value) throws IOException {
        if (!Float.isFinite(value)) throw new IOException("Non-finite saved survivor field");
        return value;
    }
}
