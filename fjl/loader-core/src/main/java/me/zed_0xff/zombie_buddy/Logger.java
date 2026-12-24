package me.zed_0xff.zombie_buddy;

import java.util.Arrays;
import java.util.stream.Collectors;

/** Common upstream logging methods, routed to an explicit FJL compatibility prefix. */
public final class Logger {
    public static final int TRACE2 = 3, TRACE = 2, DEBUG = 1, INFO = 0, WARN = -1, ERROR = -2;
    private Logger() {}
    public static void log(int level, String message, Object... args) {
        String suffix = Arrays.stream(args).map(String::valueOf).collect(Collectors.joining(" "));
        (level < 0 ? System.err : System.out).println("[FJL/ZB] " + message + (suffix.isEmpty() ? "" : " " + suffix));
    }
    public static void info(String message, Object... args) { log(INFO, message, args); }
    public static void warn(String message, Object... args) { log(WARN, message, args); }
    public static void error(String message, Object... args) { log(ERROR, message, args); }
    public static void debug(String message, Object... args) { log(DEBUG, message, args); }
    public static void trace(String message, Object... args) { log(TRACE, message, args); }
    public static void printStackTrace(Throwable failure) { failure.printStackTrace(System.err); }
}
