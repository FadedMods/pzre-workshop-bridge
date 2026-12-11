package pzre.bridge;

import java.util.HashMap;
import java.util.Map;

/** Item types from the fork's registry at startup. */
public final class NativeItemFactory {
    private static volatile Map<String, Integer> definitions = Map.of();

    private NativeItemFactory() {}

    private static void installDefinitions(String[] types, int[] kinds) {
        var current = new HashMap<String, Integer>();
        for (int index = 0; index < types.length; ++index)
            current.put(types[index], kinds[index]);
        definitions = Map.copyOf(current);
    }

    public static String resolveNormalType(String type) {
        if (type == null || type.isEmpty())
            return null;
        String fullType = type.indexOf('.') < 0 ? "Base." + type : type;
        return definitionKind(fullType) == 0 ? fullType : null;
    }

    public static int definitionKind(String fullType) {
        return fullType == null ? -1 : definitions.getOrDefault(fullType, -1);
    }
}
