package se.krka.kahlua.stdlib;

import pzre.bridge.NativeLua.StockFunction;

public final class BaseLib extends StockFunction {
    private static final String[] names = {"tonumber", "tostring"};
    private static final BaseLib[] functions = {new BaseLib(names[0]), new BaseLib(names[1])};

    private BaseLib(String symbol) {
        super(symbol);
    }

    public static BaseLib bridgeFunction(String name) {
        return switch (name) {
            case "tonumber" -> functions[0];
            case "tostring" -> functions[1];
            default -> throw new IllegalArgumentException("Unknown Lua base function " + name);
        };
    }

    public static boolean luaEquals(Object first, Object second) {
        if (first instanceof Double left && second instanceof Double right)
            return left.doubleValue() == right.doubleValue();
        return first == second;
    }
}
