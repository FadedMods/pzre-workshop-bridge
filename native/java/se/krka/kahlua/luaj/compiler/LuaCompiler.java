package se.krka.kahlua.luaj.compiler;

import java.io.IOException;
import pzre.bridge.NativeLua;
import se.krka.kahlua.vm.KahluaTable;
import se.krka.kahlua.vm.LuaClosure;

/** Compiles Lua source in the bridge's active Lua state and supplied environment. */
public final class LuaCompiler {
    private LuaCompiler() {}

    public static LuaClosure loadstring(String source, String chunkName, KahluaTable environment) throws IOException {
        return NativeLua.compile(source, chunkName, environment);
    }
}
