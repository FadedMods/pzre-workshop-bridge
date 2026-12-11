package zombie.core.skinnedmodel.population;

import java.io.IOException;
import java.nio.file.Files;
import java.nio.file.Path;
import java.util.ArrayList;
import java.util.LinkedHashMap;
import java.util.List;
import java.util.Locale;
import java.util.Map;
import java.util.concurrent.ThreadLocalRandom;

public class OutfitManager {
    public static OutfitManager instance = new OutfitManager();
    public ArrayList<Outfit> maleOutfits = new ArrayList<>();
    public ArrayList<Outfit> femaleOutfits = new ArrayList<>();
    private final Map<String, String> modelsByItem = new LinkedHashMap<>();
    private final Map<String, String> itemNames = new LinkedHashMap<>();
    private final Map<String, Outfit.Garment> itemsByModel = new LinkedHashMap<>();
    private final Map<String, ClothingItem> clothing = new LinkedHashMap<>();
    private final Map<String, Protection> protections = new LinkedHashMap<>();

    public record Protection(float bite, float scratch, float bullet, int coverage) {}

    public Outfit GetSpecificOutfit(boolean female, String name) {
        if (name == null) return null;
        for (Outfit outfit : female ? femaleOutfits : maleOutfits)
            if (name.equalsIgnoreCase(outfit.name)) return outfit;
        return null;
    }

    public Outfit FindMaleOutfit(String name) { return GetSpecificOutfit(false, name); }
    public Outfit FindFemaleOutfit(String name) { return GetSpecificOutfit(true, name); }
    public Outfit GetRandomOutfit(boolean female) { return random(female ? femaleOutfits : maleOutfits); }
    public Outfit GetRandomNonSillyOutfit(boolean female) {
        return random((female ? femaleOutfits : maleOutfits).stream().filter(outfit -> !outfit.isSilly()).toList());
    }

    private static Outfit random(List<Outfit> outfits) {
        return outfits.isEmpty() ? null : outfits.get(ThreadLocalRandom.current().nextInt(outfits.size()));
    }

    public String clothingModel(String type) { return type == null ? null : modelsByItem.get(key(type)); }
    public String displayName(String type) { return type == null ? null : itemNames.get(key(type)); }
    public ClothingItem clothingItem(String model) { return model == null ? null : clothing.get(key(model)); }
    public Protection clothingProtection(String type) { return type == null ? null : protections.get(key(type)); }
    public String garmentType(String model) {
        Outfit.Garment garment = model == null ? null : itemsByModel.get(key(model));
        return garment == null ? null : garment.type();
    }

    public static void loadNative(List<String> rows, Path itemTable, Map<String, String> aliases) throws IOException {
        var manager = new OutfitManager();
        try (var input = Files.lines(itemTable)) {
            input.filter(line -> !line.startsWith("#")).forEach(line -> manager.addItem(line, aliases));
        }
        var garmentIds = new LinkedHashMap<Integer, Outfit.Garment>();
        var meshes = new LinkedHashMap<Integer, String>();
        var textures = new LinkedHashMap<Integer, String>();
        var defaults = new LinkedHashMap<String, Outfit.Garment>();
        var outfits = new ArrayList<Definition>();
        Definition current = null;
        try {
            for (String row : rows) {
                if (row.isEmpty()) continue;
                String[] tokens = row.strip().split(" +");
                switch (tokens[0]) {
                    case "mesh" -> meshes.put(Integer.parseInt(tokens[1]), tokens[2]);
                    case "texture" -> textures.put(Integer.parseInt(tokens[1]), tokens[2]);
                    case "item" -> {
                        garmentIds.put(Integer.parseInt(tokens[1]), manager.itemsByModel.get(key(tokens[2])));
                        var base = variants(tokens, 14, textures);
                        var choices = variants(tokens, 15 + base.size(), textures);
                        var asset = new ClothingItem(tokens[2], meshes.get(Integer.parseInt(tokens[4])),
                                meshes.get(Integer.parseInt(tokens[5])), base, choices,
                                tokens[9].equals("1"), tokens[10].equals("1"));
                        manager.clothing.put(key(tokens[2]), asset);
                    }
                    case "default" -> {
                        var garment = garmentIds.get(Integer.parseInt(tokens[2]));
                        if (garment != null) defaults.put(tokens[1], garment);
                    }
                    case "outfit" -> {
                        current = new Definition(tokens);
                        outfits.add(current);
                    }
                    case "ref" -> {
                        if (current == null) throw new IOException("Wardrobe reference precedes its outfit");
                        current.add(tokens, garmentIds);
                    }
                    default -> { }
                }
            }
        } catch (IllegalArgumentException | IndexOutOfBoundsException problem) {
            throw new IOException("Could not decode the native outfit definitions", problem);
        }
        Map<String, Outfit.Garment> fallback = Map.copyOf(defaults);
        for (Definition row : outfits) {
            var outfit = new Outfit(row.name, row.silly, row.flags, row.choices, fallback);
            (row.female ? manager.femaleOutfits : manager.maleOutfits).add(outfit);
        }
        instance = manager;
    }

    private void addItem(String row, Map<String, String> aliases) {
        String[] fields = row.split("\t");
        if (fields.length < 6) return;
        String type = aliases.getOrDefault(fields[0], "Base." + fields[0]);
        itemNames.put(key(type), fields[5]);
        for (int i = 6; i < fields.length; i++) {
            if (fields[i].startsWith("wear=")) {
                String[] wear = fields[i].substring("wear=".length()).split(";");
                if (wear.length == 9) {
                    try {
                        protections.put(key(type), new Protection(Float.parseFloat(wear[0]), Float.parseFloat(wear[1]),
                                Float.parseFloat(wear[2]), Integer.parseUnsignedInt(wear[7])));
                    } catch (NumberFormatException malformed) {
                        throw new IllegalArgumentException("Invalid native clothing protection for " + type, malformed);
                    }
                }
                continue;
            }
            if (!fields[i].startsWith("clothing=")) continue;
            String name = fields[i].substring("clothing=".length());
            if (name.isEmpty()) return;
            modelsByItem.put(key(type), name);
            var garment = new Outfit.Garment(name, type);
            if (fields[0].equalsIgnoreCase(name) || !itemsByModel.containsKey(key(name)))
                itemsByModel.put(key(name), garment);
        }
    }

    private static List<String> variants(String[] row, int start, Map<Integer, String> textures) {
        int count = Integer.parseInt(row[start]);
        if (count < 0 || count > row.length - start - 1)
            throw new IllegalArgumentException("Invalid wardrobe texture list");
        var result = new ArrayList<String>(count);
        for (int index = 1; index <= count; index++)
            result.add(textures.get(Integer.parseInt(row[start + index])));
        return result;
    }

    private static String key(String name) { return name.toLowerCase(Locale.ROOT); }

    private static final class Definition {
        private final String name;
        private final boolean female;
        private final boolean silly;
        private final boolean[] flags = new boolean[6];
        private final ArrayList<Outfit.Choice> choices = new ArrayList<>();

        Definition(String[] row) {
            name = row[1];
            female = switch (row[2]) {
                case "f" -> true;
                case "m" -> false;
                default -> throw new IllegalArgumentException("Invalid wardrobe sex");
            };
            silly = row[3].equals("1");
            for (int i = 0; i < flags.length; i++) flags[i] = row[4 + i].equals("1");
        }

        void add(String[] row, Map<Integer, Outfit.Garment> garments) {
            float chance = Float.parseFloat(row[1]);
            int alternatives = Integer.parseInt(row[3]);
            if (!Float.isFinite(chance) || chance < 0 || alternatives < 0 ||
                    alternatives > row.length - 4)
                throw new IllegalArgumentException("Invalid wardrobe garment chance or alternatives");
            var options = new ArrayList<Outfit.Garment>(alternatives + 1);
            var primary = garments.get(Integer.parseInt(row[2]));
            if (primary != null) options.add(primary);
            for (int i = 0; i < alternatives; i++) {
                var alternate = garments.get(Integer.parseInt(row[4 + i]));
                if (alternate != null) options.add(alternate);
            }
            if (!options.isEmpty()) choices.add(new Outfit.Choice(Math.min(chance, 1f), List.copyOf(options)));
        }
    }
}
