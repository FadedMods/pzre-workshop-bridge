package se.krka.kahlua.vm;

import java.util.Objects;
import pzre.bridge.NativeLua;

public final class KahluaThread {
    private final KahluaTable environment;

    public KahluaThread(KahluaTable environment) {
        this.environment = Objects.requireNonNull(environment);
    }

    public KahluaTable getEnvironment() {
        return environment;
    }

    public Object call(Object function, Object first, Object second, Object third) {
        Object[] result = pcall(function, new Object[] { first, second, third });
        if (Boolean.TRUE.equals(result[0])) return result.length > 1 ? result[1] : null;
        throw new IllegalStateException(String.valueOf(result[1]));
    }

    public Object[] pcall(Object function, Object[] arguments) {
        return NativeLua.protectedCall(environment, function, arguments);
    }

    public boolean step;
}
