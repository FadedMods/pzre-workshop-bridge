package com.fadedmods.fjl.core.log;

import com.fadedmods.fjl.api.FJLLogger;

import java.io.IOException;
import java.io.PrintStream;
import java.io.PrintWriter;
import java.io.StringWriter;
import java.nio.charset.StandardCharsets;
import java.nio.file.Files;
import java.nio.file.Path;
import java.nio.file.StandardOpenOption;
import java.time.LocalDateTime;
import java.time.format.DateTimeFormatter;
import java.util.Objects;
import java.util.concurrent.locks.ReentrantLock;

/**
 * Loader-owned logger writing to console and fjl-latest.log.
 * Does not use SLF4J.
 */
public final class FJLLoggerImpl implements FJLLogger {

    private static final DateTimeFormatter TS = DateTimeFormatter.ofPattern("yyyy-MM-dd HH:mm:ss.SSS");
    // The game redirects the system streams to DebugLog, which can load game classes.
    // Calling it inside a transformer would define those classes without instrumentation.
    private static final PrintStream CONSOLE_OUT = System.out;
    private static final PrintStream CONSOLE_ERR = System.err;

    private final String name;
    private final Path logFile;
    private final boolean debug;
    private final ReentrantLock lock;
    private final PrintWriter fileWriter;

    public FJLLoggerImpl(String name, Path logFile, boolean debug) {
        this.name = Objects.requireNonNull(name, "name");
        this.logFile = logFile;
        this.debug = debug;
        this.lock = new ReentrantLock();
        this.fileWriter = openWriter(logFile);
    }

    private static PrintWriter openWriter(Path logFile) {
        if (logFile == null) {
            return null;
        }
        try {
            Files.createDirectories(logFile.getParent());
            return new PrintWriter(Files.newBufferedWriter(
                    logFile,
                    StandardCharsets.UTF_8,
                    StandardOpenOption.CREATE,
                    StandardOpenOption.TRUNCATE_EXISTING,
                    StandardOpenOption.WRITE
            ), true);
        } catch (IOException e) {
            CONSOLE_ERR.println("[FJL] Failed to open log file " + logFile + ": " + e.getMessage());
            e.printStackTrace(CONSOLE_ERR);
            return null;
        }
    }

    public static FJLLoggerImpl bootstrap(boolean debug) {
        return new FJLLoggerImpl("FJL", null, debug);
    }

    public FJLLoggerImpl withLogFile(Path path) {
        return new FJLLoggerImpl(name, path, debug);
    }

    @Override
    public void trace(String message) {
        if (debug) {
            log("TRACE", message, null);
        }
    }

    @Override
    public void debug(String message) {
        if (debug) {
            log("DEBUG", message, null);
        }
    }

    @Override
    public void info(String message) {
        log("INFO", message, null);
    }

    @Override
    public void warn(String message) {
        log("WARN", message, null);
    }

    @Override
    public void error(String message) {
        log("ERROR", message, null);
    }

    @Override
    public void error(String message, Throwable cause) {
        log("ERROR", message, cause);
    }

    @Override
    public void warn(String message, Throwable cause) {
        log("WARN", message, cause);
    }

    @Override
    public FJLLogger getChild(String childName) {
        return new FJLLoggerImpl(name + "/" + childName, logFile, debug, lock, fileWriter);
    }

    private FJLLoggerImpl(String name, Path logFile, boolean debug, ReentrantLock lock, PrintWriter fileWriter) {
        this.name = name;
        this.logFile = logFile;
        this.debug = debug;
        this.lock = lock;
        this.fileWriter = fileWriter;
    }

    private void log(String level, String message, Throwable cause) {
        String line = TS.format(LocalDateTime.now()) + " [" + level + "] [" + name + "] " + message;
        lock.lock();
        try {
            if ("ERROR".equals(level) || "WARN".equals(level)) {
                CONSOLE_ERR.println(line);
            } else {
                CONSOLE_OUT.println(line);
            }
            if (fileWriter != null) {
                fileWriter.println(line);
                if (cause != null) {
                    StringWriter sw = new StringWriter();
                    cause.printStackTrace(new PrintWriter(sw));
                    fileWriter.print(sw);
                    fileWriter.flush();
                }
            }
            if (cause != null && ("ERROR".equals(level) || "WARN".equals(level))) {
                cause.printStackTrace(CONSOLE_ERR);
            }
        } finally {
            lock.unlock();
        }
    }

    public void close() {
        lock.lock();
        try {
            if (fileWriter != null) {
                fileWriter.flush();
                fileWriter.close();
            }
        } finally {
            lock.unlock();
        }
    }

    public Path getLogFile() {
        return logFile;
    }
}
