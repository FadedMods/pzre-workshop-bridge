package pzre.bridge;

import java.io.IOException;
import java.nio.ByteBuffer;
import java.nio.charset.StandardCharsets;
import java.nio.file.Files;
import java.nio.file.Path;
import java.util.ArrayList;
import java.util.Arrays;
import java.util.LinkedHashMap;
import java.util.LinkedHashSet;
import java.util.List;
import java.util.Map;
import java.util.Set;
import zombie.characters.WornItems.BodyLocationGroup;
import zombie.characters.WornItems.BodyLocations;
import zombie.core.skinnedmodel.population.OutfitManager;
import zombie.scripting.objects.ItemBodyLocation;

final class Wardrobe {
    record Snapshot(Set<Relation> edits) {}

    private record Relation(int from, int target) {
        String row() { return "hide " + from + " " + target + "\n"; }
    }

    private final byte[] source;
    private final int sectionSizeOffset;
    private final int outfitsOffset;
    private final List<String> outfits;
    private final Map<Integer, ItemBodyLocation> locations = new LinkedHashMap<>();
    private final Set<Integer> multiItem = new LinkedHashSet<>();
    private final Set<Relation> original = new LinkedHashSet<>();

    Wardrobe(Path file) throws IOException {
        source = Files.readAllBytes(file);
        var bytes = ByteBuffer.wrap(source);
        var cbor = new Cbor(bytes);
        expect(cbor.read(6) == 55799 && cbor.read(5) == 5);
        cbor.text("pz");
        cbor.text("PZDF");
        cbor.text("kind");
        cbor.text("ZMSH");
        cbor.text("stamp");
        cbor.skip(cbor.read(2));
        cbor.text("version");
        expect(cbor.read(0) == 2);
        cbor.text("sections");
        expect(cbor.read(4) == 2 && cbor.read(5) == 2);
        cbor.text("len");
        int meshSize = cbor.read(0);
        cbor.text("name");
        cbor.text("meshes");
        expect(cbor.read(5) == 2);
        cbor.text("len");
        sectionSizeOffset = bytes.position();
        int outfitsSize = cbor.read(0);
        cbor.text("name");
        cbor.text("outfits");
        expect(cbor.read(2) == meshSize);
        cbor.skip(meshSize);
        expect(cbor.read(3) == outfitsSize && bytes.remaining() == outfitsSize);
        outfitsOffset = bytes.position();
        String contents = new String(source, outfitsOffset, outfitsSize, StandardCharsets.UTF_8);
        expect(contents.endsWith("\n"));
        outfits = Arrays.asList(contents.split("\n", -1));
        for (String row : outfits) {
            if (row.startsWith("location ")) {
                String[] columns = row.split(" ");
                expect(columns.length == 4);
                int index = Integer.parseInt(columns[1]);
                expect(index >= 0 && locations.putIfAbsent(index, ItemBodyLocation.register(columns[2])) == null);
                if (columns[3].equals("1")) multiItem.add(index);
            } else if (row.startsWith("hide ")) {
                Relation relation = relation(row);
                expect(locations.containsKey(relation.from) && locations.containsKey(relation.target));
                expect(original.add(relation));
            }
        }
        expect(!locations.isEmpty() && !original.isEmpty());
    }

    void expose() {
        setRelations(original);
    }

    void installOutfits(Path items, Map<String, String> aliases) throws IOException {
        OutfitManager.loadNative(outfits, items, aliases);
    }

    Snapshot checkpoint() {
        return new Snapshot(relations());
    }

    void restore(Snapshot checkpoint) {
        setRelations(checkpoint.edits());
    }

    private void setRelations(Set<Relation> relations) {
        var group = new BodyLocationGroup("Human");
        for (var location : locations.entrySet()) {
            group.getOrCreateLocation(location.getValue()).setMultiItem(multiItem.contains(location.getKey()));
        }
        for (Relation relation : relations) {
            group.setHideModel(locations.get(relation.from), locations.get(relation.target));
        }
        BodyLocations.installGroup(group);
    }

    private Set<Relation> relations() {
        BodyLocationGroup group = BodyLocations.getGroup("Human");
        var edited = new LinkedHashSet<Relation>();
        for (var from : locations.entrySet()) {
            for (var target : locations.entrySet()) {
                if (group.isHideModel(from.getValue(), target.getValue())) {
                    edited.add(new Relation(from.getKey(), target.getKey()));
                }
            }
        }
        return edited;
    }

    byte[] render() throws IOException {
        Set<Relation> edited = relations();
        if (edited.equals(original)) return null;
        int editedCount = edited.size();
        var rows = new ArrayList<String>();
        for (String row : outfits) {
            if (!row.startsWith("hide ") || edited.remove(relation(row))) rows.add(row);
        }
        var added = new StringBuilder();
        for (Relation relation : edited) added.append(relation.row());
        int insertion = 0;
        while (insertion < rows.size() && !rows.get(insertion).startsWith("item ")) insertion++;
        expect(insertion < rows.size());
        if (!added.isEmpty()) rows.add(insertion, added.toString().stripTrailing());
        byte[] text = String.join("\n", rows).getBytes(StandardCharsets.UTF_8);
        expect(source[sectionSizeOffset] == 0x1a && source[outfitsOffset - 5] == 0x7a);
        byte[] overlay = Arrays.copyOf(source, outfitsOffset + text.length);
        var bytes = ByteBuffer.wrap(overlay);
        bytes.putInt(sectionSizeOffset + 1, text.length);
        bytes.putInt(outfitsOffset - 4, text.length);
        System.arraycopy(text, 0, overlay, outfitsOffset, text.length);
        System.out.println("Wardrobe hide rules: " + original.size() + " -> " + editedCount);
        return overlay;
    }

    private static Relation relation(String row) throws IOException {
        String[] columns = row.split(" ");
        expect(columns.length == 3);
        return new Relation(Integer.parseInt(columns[1]), Integer.parseInt(columns[2]));
    }

    private static void expect(boolean condition) throws IOException {
        if (!condition) throw new IOException("Unrecognized PZ: RE wardrobe data");
    }
}
