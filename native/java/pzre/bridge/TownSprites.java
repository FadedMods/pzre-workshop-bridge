package pzre.bridge;

import java.io.IOException;
import java.nio.BufferUnderflowException;
import java.nio.ByteBuffer;
import java.nio.file.Files;
import java.nio.file.Path;
import java.util.List;

/** Resolves streamed town tile IDs to the sprite names in the installed PZ: RE catalog. */
public final class TownSprites {
    private static final int SPRITE_STRIDE = 36;
    private final List<String> names;

    private TownSprites(List<String> names) {
        this.names = names;
    }

    public static TownSprites load(Path catalog) throws IOException {
        var cbor = new Cbor(ByteBuffer.wrap(Files.readAllBytes(catalog)));
        try {
            expect(cbor.read(6) == 55799 && cbor.read(5) == 5);
            cbor.text("pz");
            cbor.text("PZDF");
            cbor.text("kind");
            cbor.text("TWNC");
            cbor.text("stamp");
            cbor.skip(cbor.read(2));
            cbor.text("version");
            expect(cbor.read(0) == 6);
            cbor.text("sections");
            int count = cbor.read(4);
            expect(count >= 2);
            int spriteBytes = readSection(cbor, "sprites");
            int nameBytes = readSection(cbor, "names");
            for (int i = 2; i < count; i++) {
                expect(cbor.read(5) == 2);
                cbor.text("len");
                cbor.read(0);
                cbor.text("name");
                cbor.skip(cbor.read(3));
            }
            expect(cbor.read(2) == spriteBytes);
            cbor.skip(spriteBytes);
            String text = cbor.text(nameBytes);
            List<String> names = text.lines().toList();
            expect(spriteBytes % SPRITE_STRIDE == 0 && names.size() == spriteBytes / SPRITE_STRIDE);
            return new TownSprites(names);
        } catch (BufferUnderflowException error) {
            throw new IOException("Truncated PZ: RE town sprite catalog", error);
        }
    }

    private static int readSection(Cbor cbor, String name) throws IOException {
        expect(cbor.read(5) == 2);
        cbor.text("len");
        int length = cbor.read(0);
        cbor.text("name");
        cbor.text(name);
        return length;
    }

    private static void expect(boolean condition) throws IOException {
        if (!condition) throw new IOException("Unrecognized PZ: RE town sprite catalog");
    }

    public String name(int spriteId) {
        return names.get(spriteId);
    }
}
