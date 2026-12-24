package com.fadedmods.fjl.api;

/**
 * Loader-owned logger. Plugins must not pull in SLF4J bindings.
 */
public interface FJLLogger {

    void trace(String message);

    void debug(String message);

    void info(String message);

    void warn(String message);

    void error(String message);

    void error(String message, Throwable cause);

    void warn(String message, Throwable cause);

    FJLLogger getChild(String name);
}
