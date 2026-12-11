package se.krka.kahlua.stdlib;

import pzre.bridge.NativeLua.StockFunction;

public final class TableLib extends StockFunction {
    private static final String[] names = {"pairs"};
    private static final TableLib[] functions = {new TableLib(names[0])};

    private TableLib(String symbol) {
        super(symbol);
    }

    public static TableLib bridgePairs() {
        return functions[0];
    }
}
