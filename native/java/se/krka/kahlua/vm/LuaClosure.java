package se.krka.kahlua.vm;

import pzre.bridge.NativeLua;

public final class LuaClosure extends NativeLua.Reference {
    private LuaClosure(long token) {
        super(token);
    }

    public se.krka.kahlua.vm.Prototype prototype;
}
