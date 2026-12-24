package com.fadedmods.fjl.agent;

import com.fadedmods.fjl.api.LaunchJarFingerprint;
import com.fadedmods.fjl.core.LoaderEngine;

import java.lang.instrument.Instrumentation;

/**
 * Static Java agent bootstrap for Faded's Java Loader.
 * <p>
 * Production installs MUST use {@code -javaagent:FadedJavaLoader-Agent.jar}.
 * Dynamic attach ({@link #agentmain}) exists only as a development diagnostic
 * and is not the supported production mechanism.
 */
public final class FJLAgent {

    private FJLAgent() {
    }

    /**
     * Called by the JVM before the application main method.
     * Must not load Project Zomboid application classes here.
     */
    public static void premain(String agentArgs, Instrumentation instrumentation) {
        System.out.println("[FJL] premain starting (static javaagent)");
        if (instrumentation == null) {
            System.err.println("[FJL] Instrumentation is null — cannot start loader");
            return;
        }
        // Register transformers and discover plugins before game classes load.
        // Never Class.forName("zombie...") from this method.
        LaunchJarFingerprint.begin();
        try {
            if (LoaderEngine.start(instrumentation, agentArgs)) {
                System.out.println("[FJL] premain complete");
            } else {
                System.err.println("[FJL] premain failed safely; Project Zomboid will continue without Java plugins");
            }
        } finally {
            LaunchJarFingerprint.end();
        }
    }

    /**
     * DEVELOPMENT DIAGNOSTIC ONLY.
     * Dynamic attach is not supported for production Project Zomboid installs.
     */
    public static void agentmain(String agentArgs, Instrumentation instrumentation) {
        System.err.println("[FJL] agentmain invoked — DEVELOPMENT DIAGNOSTIC ONLY, not for production");
        System.err.println("[FJL] Production installs must use static -javaagent at JVM start");
        if (instrumentation == null) {
            System.err.println("[FJL] Instrumentation is null in agentmain");
            return;
        }
        if (!LoaderEngine.start(instrumentation, agentArgs)) {
            System.err.println("[FJL] diagnostic attach did not initialize the loader");
        }
    }
}
