package com.fadedmods.fjl.api;

/**
 * Base checked exception for recoverable loader/plugin failures.
 */
public class FJLException extends Exception {

    public FJLException(String message) {
        super(message);
    }

    public FJLException(String message, Throwable cause) {
        super(message, cause);
    }
}
