package pzre.bridge;

import java.io.IOException;
import java.nio.charset.StandardCharsets;
import java.nio.file.Files;
import java.nio.file.Path;
import java.util.HashMap;
import java.util.List;
import java.util.Map;
import java.util.regex.Pattern;

/** Head condition values from the item scripts selected for the current profile. */
public final class ItemHeadConditions {
    private static final Pattern COMMENTS = Pattern.compile("/\\*[\\s\\S]*?\\*/|//[^\\r\\n]*");
    private static final Pattern BLOCKS = Pattern.compile("(?m)^[\\t ]*(module|item)\\s+([\\w$.]+)\\s*\\{|[{}]");
    private static final Pattern PROPERTY =
            Pattern.compile("(?m)^[\\t ]*(HeadCondition|HeadConditionMax)\\s*=\\s*(\\d+)\\s*(?=,|$)");

    public record Definition(int initial, int maximum) {}
    private static volatile Map<String, Definition> definitions = Map.of();

    private ItemHeadConditions() {}

    public static Definition get(String fullType) { return definitions.get(fullType); }

    static void load(Path stockMedia, List<Path> selectedMedia) {
        var found = new HashMap<String, Definition>();
        if (stockMedia != null) loadScripts(stockMedia.resolve("scripts"), found);
        for (Path media : selectedMedia) loadScripts(media.resolve("scripts"), found);
        definitions = Map.copyOf(found);
    }

    private static void loadScripts(Path scripts, Map<String, Definition> found) {
        if (!Files.isDirectory(scripts)) return;
        try (var files = Files.walk(scripts)) {
            for (Path file : files.filter(Files::isRegularFile)
                    .filter(path -> path.getFileName().toString().endsWith(".txt")).sorted().toList()) {
                try {
                    read(new String(Files.readAllBytes(file), StandardCharsets.UTF_8), found);
                } catch (IOException failure) {
                    System.err.println("Could not read item head condition from " + file + " (" + failure.getMessage() + ")");
                }
            }
        } catch (IOException failure) {
            System.err.println("Could not list item scripts in " + scripts + " (" + failure.getMessage() + ")");
        }
    }

    private static void read(String source, Map<String, Definition> found) {
        String text = COMMENTS.matcher(source).replaceAll("");
        var blocks = BLOCKS.matcher(text);
        String module = null;
        String item = null;
        int depth = 0;
        int itemStart = 0;
        while (blocks.find()) {
            if (blocks.group().equals("}")) {
                if (depth == 2 && item != null) {
                    readItem(module + "." + item, text.substring(itemStart, blocks.start()), found);
                    item = null;
                }
                if (--depth == 0) module = null;
                continue;
            }
            if ("module".equals(blocks.group(1)) && depth == 0) {
                module = blocks.group(2);
            } else if ("item".equals(blocks.group(1)) && depth == 1 && module != null) {
                item = blocks.group(2);
                itemStart = blocks.end();
            }
            ++depth;
        }
    }

    private static void readItem(String key, String body, Map<String, Definition> found) {
        int initial = -1;
        int maximum = -1;
        var properties = PROPERTY.matcher(body);
        while (properties.find()) {
            int value;
            try {
                value = Integer.parseInt(properties.group(2));
            } catch (NumberFormatException invalid) {
                continue;
            }
            if (properties.group(1).equals("HeadCondition")) initial = value;
            else maximum = value;
        }
        if (initial >= 0) {
            found.put(key, new Definition(initial, maximum));
        } else if (maximum >= 0) {
            var original = found.get(key);
            if (original != null) found.put(key, new Definition(original.initial(), maximum));
        }
    }
}
