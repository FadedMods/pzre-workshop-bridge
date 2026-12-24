package pzre.bridge;

public final class NativeClimate {
    public enum Field {
        TEMPERATURE, HUMIDITY, WIND, WIND_DEGREES, FOG, PRECIPITATION, CLOUD, DAYLIGHT, NIGHT, AMBIENT
    }

    private NativeClimate() {}

    public static float get(Field field) {
        long world = world();
        float value = Float.NaN;
        if (world != 0) {
            try { value = read(world, field.ordinal()); } catch (UnsatisfiedLinkError ignored) {}
        }
        if (Float.isFinite(value)) return value;
        return field == Field.DAYLIGHT || field == Field.AMBIENT ? 1f : 0f;
    }

    public static int getPrecipitation() {
        long world = world();
        if (world == 0) return 0;
        try { return precipitation(world); } catch (UnsatisfiedLinkError ignored) { return 0; }
    }

    private static long world() {
        var player = NativeActors.localPlayer();
        return player == null ? 0 : player.world();
    }

    private static native float read(long world, int field);
    private static native int precipitation(long world);
}
