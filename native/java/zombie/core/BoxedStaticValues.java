package zombie.core;

public final class BoxedStaticValues {
    private static final int HALF_STEP_LIMIT = 20_000;
    private static final int FIRST_INDEX = 1 - HALF_STEP_LIMIT;
    private static final Double[] cached = new Double[2 * HALF_STEP_LIMIT - 1];

    static {
        for (int index = 0; index < cached.length; index++) {
            cached[index] = (index + FIRST_INDEX) * 0.5;
        }
    }

    private BoxedStaticValues() {}

    public static Double toDouble(double value) {
        double halves = 2 * value;
        if (halves > -HALF_STEP_LIMIT && halves < HALF_STEP_LIMIT && halves == (int) halves)
            return cached[(int) halves - FIRST_INDEX];
        return value;
    }
}
