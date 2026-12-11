package pzre.bridge;

import java.nio.charset.StandardCharsets;
import zombie.SandboxOptions;

public final class NativeSandbox {
    private NativeSandbox() {}

    public static Object value(String name) {
        if (name == null) return null;
        Object value = valueNative(name.getBytes(StandardCharsets.UTF_8));
        return value instanceof byte[] text ? new String(text, StandardCharsets.UTF_8) : value;
    }

    private static native Object valueNative(byte[] name);
    public static native int dayLengthMinutes();
    public static native void refreshLuaValues();

    // Called after the Java Lua environment and the native SandboxVars are available.
    private static void publish() {
        SandboxOptions.getInstance().toLua();
    }
}
