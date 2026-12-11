package se.krka.kahlua.vm;

import java.util.Locale;
import zombie.core.BoxedStaticValues;

public final class KahluaUtil {
    private KahluaUtil() {}

    public static Double toDouble(double value) { return BoxedStaticValues.toDouble(value); }
    public static Double toDouble(long value) { return toDouble((double) value); }
    public static Boolean toBoolean(boolean value) { return Boolean.valueOf(value); }

    public static boolean boolEval(Object value) {
        return value != null && value != Boolean.FALSE;
    }

    public static Double rawTonumber(Object value) {
        if (value instanceof Double number) return number;
        return value instanceof String text ? tonumber(text) : null;
    }

    public static Double tonumber(String text) { return tonumber(text, 10); }

    public static Double tonumber(String text, int radix) {
        if (radix < Character.MIN_RADIX || radix > Character.MAX_RADIX)
            throw new IllegalArgumentException("base out of range");
        try {
            return radix == 10 ? toDouble(Double.parseDouble(text)) : toDouble(Integer.parseInt(text, radix));
        } catch (NumberFormatException invalid) {
            String lower = text.toLowerCase(Locale.ROOT);
            if (lower.endsWith("nan")) return toDouble(Double.NaN);
            if (lower.endsWith("inf"))
                return toDouble(lower.startsWith("-") ? Double.NEGATIVE_INFINITY : Double.POSITIVE_INFINITY);
            return null;
        }
    }

    public static String rawTostring(Object value) {
        if (value instanceof String text) return text;
        return value instanceof Double number ? numberToString(number) : null;
    }

    public static String numberToString(Double value) {
        if (value.isNaN()) return "nan";
        if (value.isInfinite()) return value < 0 ? "-inf" : "inf";
        if (Math.floor(value) == value && Math.abs(value) < 1e14) return Long.toString(value.longValue());
        return value.toString();
    }
}
