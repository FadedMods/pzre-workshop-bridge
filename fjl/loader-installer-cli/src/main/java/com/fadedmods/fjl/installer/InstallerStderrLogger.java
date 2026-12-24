package com.fadedmods.fjl.installer;

import com.fadedmods.fjl.api.FJLLogger;

/** Keeps machine-readable CLI JSON on stdout while retaining complete errors on stderr. */
public final class InstallerStderrLogger implements FJLLogger {

    private final String name;

    public InstallerStderrLogger() {
        this("FJL installer");
    }

    private InstallerStderrLogger(String name) {
        this.name = name;
    }

    @Override public void trace(String message) { log("TRACE", message, null); }
    @Override public void debug(String message) { log("DEBUG", message, null); }
    @Override public void info(String message) { log("INFO", message, null); }
    @Override public void warn(String message) { log("WARN", message, null); }
    @Override public void error(String message) { log("ERROR", message, null); }
    @Override public void error(String message, Throwable cause) { log("ERROR", message, cause); }
    @Override public void warn(String message, Throwable cause) { log("WARN", message, cause); }

    @Override
    public FJLLogger getChild(String childName) {
        return new InstallerStderrLogger(name + "/" + childName);
    }

    private void log(String level, String message, Throwable cause) {
        System.err.println("[" + level + "] [" + name + "] " + message);
        if (cause != null) {
            cause.printStackTrace(System.err);
        }
    }
}
