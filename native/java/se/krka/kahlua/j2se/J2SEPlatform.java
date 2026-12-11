package se.krka.kahlua.j2se;

import pzre.bridge.NativeLua;
import se.krka.kahlua.vm.KahluaTable;
import se.krka.kahlua.vm.Platform;

/** Allocates Java-visible tables in the active Lua interpreter. */
public class J2SEPlatform implements Platform {
    private static final J2SEPlatform INSTANCE = new J2SEPlatform();

    public static J2SEPlatform getInstance() { return INSTANCE; }

    @Override public double pow(double base, double exponent) { return Math.pow(base, exponent); }

    @Override public KahluaTable newTable() { return NativeLua.newTable(); }
}
