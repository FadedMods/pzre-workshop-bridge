package se.krka.kahlua.stdlib;

import pzre.bridge.NativeLua.StockFunction;

public final class StringLib extends StockFunction {
    private static final String[] names = {"match", "find"};
    private static final StringLib[] functions = {new StringLib(names[0]), new StringLib(names[1])};

    private StringLib(String name) {
        super("string." + name);
    }

    public static StringLib bridgeFunction(String name) {
        return switch (name) {
            case "match" -> functions[0];
            case "find" -> functions[1];
            default -> throw new IllegalArgumentException("Unknown Lua string function " + name);
        };
    }
}
