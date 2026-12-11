package se.krka.kahlua.j2se;

import java.util.Map;
import pzre.bridge.NativeLua;

/** Java handle to a Lua table in the active interpreter. */
public final class KahluaTableImpl extends NativeLua.Table {
    public KahluaTableImpl(Map<Object, Object> entries) {
        super(entries);
    }

    private KahluaTableImpl(long token) {
        super(token);
    }

    public KahluaTableImpl getRewriteTable() {
        return rewrite();
    }

    public void setRewriteTable(Object replacement) {
        rewrite((KahluaTableImpl) replacement);
    }
}
