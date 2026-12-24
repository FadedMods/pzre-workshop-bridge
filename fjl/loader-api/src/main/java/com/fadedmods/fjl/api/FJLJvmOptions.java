package com.fadedmods.fjl.api;

/** Startup settings required before premain for a JVM that transforms game classes. */
public final class FJLJvmOptions {
    public static final String AOT_DISABLED = "-XX:AOTMode=off";

    private FJLJvmOptions() {}

    public static boolean isAotOption(String argument) {
        return argument.startsWith("-XX:AOTMode=")
                || argument.startsWith("-XX:AOTCache=")
                || argument.startsWith("-XX:AOTCacheOutput=")
                || argument.startsWith("-XX:AOTConfiguration=");
    }
}
