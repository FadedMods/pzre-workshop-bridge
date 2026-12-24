package com.fadedmods.fjl.core.manifest;

public class ManifestValidationException extends RuntimeException {

    public ManifestValidationException(String message) {
        super(message);
    }

    public ManifestValidationException(String message, Throwable cause) {
        super(message, cause);
    }
}
