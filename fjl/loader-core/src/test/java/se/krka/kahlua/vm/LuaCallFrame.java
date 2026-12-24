package se.krka.kahlua.vm;

import java.util.ArrayList;
import java.util.Collections;
import java.util.List;

public final class LuaCallFrame {
    private final List<Object> arguments;
    private final List<Object> results = new ArrayList<>();

    public LuaCallFrame(List<Object> arguments) {
        this.arguments = List.copyOf(arguments);
    }

    public Object get(int index) {
        return arguments.get(index);
    }

    public int push(Object value) {
        results.add(value);
        return 1;
    }

    public List<Object> results() {
        return Collections.unmodifiableList(new ArrayList<>(results));
    }
}
