package pzre.bridge;

import java.lang.instrument.Instrumentation;

public final class InstrumentationAgent {
    private static Instrumentation instrumentation;

    private InstrumentationAgent() {}

    public static void premain(String arguments, Instrumentation active) {
        instrumentation = active;
    }

    static Instrumentation get() {
        if (instrumentation == null) throw new IllegalStateException("Java instrumentation is unavailable");
        return instrumentation;
    }
}
