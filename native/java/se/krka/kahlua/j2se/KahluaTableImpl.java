package se.krka.kahlua.j2se;

import java.util.Map;
import pzre.bridge.NativeLua;

/** Java handle to a Lua table in the active interpreter. */
public final class KahluaTableImpl extends NativeLua.Table {
    public final Map<Object, Object> delegate;
    public se.krka.kahlua.vm.KahluaTable reloadReplace;
    public KahluaTableImpl(Map<Object, Object> entries) {
        super(entries);
        this.delegate = entries != null ? entries : new java.util.HashMap<>();
    }

    private KahluaTableImpl(long token) {
        super(token);
        this.delegate = new java.util.HashMap<>();
    }

    public KahluaTableImpl getRewriteTable() {
        return rewrite();
    }

    public void setRewriteTable(Object replacement) {
        rewrite((KahluaTableImpl) replacement);
    }

    @Override
    public java.lang.Object rawget(java.lang.Object p0) { return super.rawget(p0); }

    @Override
    public java.lang.Object rawget(int p0) { return super.rawget(p0); }
}
