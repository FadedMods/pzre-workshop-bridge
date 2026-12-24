package com.fadedmods.fjl.core.log;

import org.junit.jupiter.api.Test;
import org.junit.jupiter.api.io.TempDir;
import org.junit.jupiter.api.parallel.ResourceLock;

import java.io.ByteArrayOutputStream;
import java.io.PrintStream;
import java.nio.file.Files;
import java.nio.file.Path;

import static org.junit.jupiter.api.Assertions.assertEquals;
import static org.junit.jupiter.api.Assertions.assertTrue;
import static org.junit.jupiter.api.parallel.Resources.SYSTEM_ERR;
import static org.junit.jupiter.api.parallel.Resources.SYSTEM_OUT;

class FJLLoggerImplTest {
    @Test
    @ResourceLock(SYSTEM_OUT)
    @ResourceLock(SYSTEM_ERR)
    void redirectedGameConsoleIsNotCalledDuringLoaderLogging(@TempDir Path directory) throws Exception {
        Path log = directory.resolve("fjl-latest.log");
        var logger = new FJLLoggerImpl("FJL", log, false);
        var gameConsole = new ByteArrayOutputStream();
        PrintStream originalOut = System.out;
        PrintStream originalErr = System.err;

        try (var redirected = new PrintStream(gameConsole)) {
            System.setOut(redirected);
            System.setErr(redirected);
            var child = logger.getChild("transformer");
            child.info("Selected the installed game class");
            child.warn("Transform warning", new IllegalStateException("Test cause"));
        } finally {
            System.setOut(originalOut);
            System.setErr(originalErr);
            logger.close();
        }

        assertEquals(0, gameConsole.size());
        String loaderLog = Files.readString(log);
        assertTrue(loaderLog.contains("Selected the installed game class"));
        assertTrue(loaderLog.contains("Transform warning"));
        assertTrue(loaderLog.contains("Test cause"));
    }
}
