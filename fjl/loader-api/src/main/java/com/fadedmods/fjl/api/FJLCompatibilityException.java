package com.fadedmods.fjl.api;

/**
 * Thrown when a required transformation or build compatibility check fails.
 */
public class FJLCompatibilityException extends FJLException {

    private final String pluginId;
    private final String targetClass;
    private final String targetMethod;
    private final String expectedDescriptor;
    private final String detectedBuild;

    public FJLCompatibilityException(
            String message,
            String pluginId,
            String targetClass,
            String targetMethod,
            String expectedDescriptor,
            String detectedBuild
    ) {
        super(message);
        this.pluginId = pluginId;
        this.targetClass = targetClass;
        this.targetMethod = targetMethod;
        this.expectedDescriptor = expectedDescriptor;
        this.detectedBuild = detectedBuild;
    }

    public FJLCompatibilityException(
            String message,
            Throwable cause,
            String pluginId,
            String targetClass,
            String targetMethod,
            String expectedDescriptor,
            String detectedBuild
    ) {
        super(message, cause);
        this.pluginId = pluginId;
        this.targetClass = targetClass;
        this.targetMethod = targetMethod;
        this.expectedDescriptor = expectedDescriptor;
        this.detectedBuild = detectedBuild;
    }

    public String getPluginId() {
        return pluginId;
    }

    public String getTargetClass() {
        return targetClass;
    }

    public String getTargetMethod() {
        return targetMethod;
    }

    public String getExpectedDescriptor() {
        return expectedDescriptor;
    }

    public String getDetectedBuild() {
        return detectedBuild;
    }

    @Override
    public String getMessage() {
        return super.getMessage()
                + " [plugin=" + pluginId
                + ", class=" + targetClass
                + ", method=" + targetMethod
                + ", descriptor=" + expectedDescriptor
                + ", build=" + detectedBuild + "]";
    }
}
