package se.krka.kahlua.vm;

import java.util.ArrayList;
import java.util.Arrays;
import java.util.Collections;
import pzre.bridge.NativeLua;
import zombie.Lua.LuaManager;

public final class LuaCallFrame {
    private final ArrayList<Object> stack;

    public LuaCallFrame(Object[] arguments) {
        stack = new ArrayList<>(Arrays.asList(arguments));
    }

    public Object get(int index) {
        return index >= 0 && index < stack.size() ? stack.get(index) : null;
    }

    public void set(int index, Object value) {
        stack.set(index, value);
    }

    public int getTop() {
        return stack.size();
    }

    public void setTop(int top) {
        if (top < 0) throw new IllegalArgumentException("Lua call frame top cannot be negative");
        if (top < stack.size()) stack.subList(top, stack.size()).clear();
        else if (top > stack.size()) stack.addAll(Collections.nCopies(top - stack.size(), null));
    }

    public KahluaTable getEnvironment() {
        return NativeLua.globals();
    }

    public KahluaThread getThread() {
        return LuaManager.thread;
    }

    public Platform getPlatform() {
        return LuaManager.platform;
    }

    public int push(Object value) {
        stack.add(value);
        return 1;
    }

    public int push(Object first, Object second) {
        stack.add(first);
        stack.add(second);
        return 2;
    }

    public int pushNil() {
        return push(null);
    }

    public Object[] results(int count) {
        if (count < 0 || count > stack.size())
            throw new IllegalArgumentException("Invalid return count from Lua JavaFunction");
        return stack.subList(stack.size() - count, stack.size()).toArray();
    }
}
