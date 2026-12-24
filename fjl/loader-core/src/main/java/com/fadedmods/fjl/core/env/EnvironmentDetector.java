package com.fadedmods.fjl.core.env;

import com.fadedmods.fjl.api.FJLEnvironment;
import com.fadedmods.fjl.api.FJLGameBuild;
import com.fadedmods.fjl.api.FJLLogger;
import com.fadedmods.fjl.transform.StartupPayloadPolicy;
import com.fadedmods.fjl.transform.compat.GameBuildReader;

import java.io.IOException;
import java.nio.charset.StandardCharsets;
import java.nio.file.Files;
import java.nio.file.Path;
import java.util.List;
import java.util.Locale;

/**
 * Detects client vs dedicated-server and the local PZ build.
 */
public final class EnvironmentDetector {

    private final FJLLogger logger;

    public EnvironmentDetector(FJLLogger logger) {
        this.logger = logger;
    }

    public FJLEnvironment detectEnvironment() {
        String forced = firstNonBlank(System.getProperty("fjl.environment"), System.getenv("FJL_ENVIRONMENT"));
        if (forced != null && !forced.isBlank()) {
            try {
                FJLEnvironment environment = FJLEnvironment.valueOf(forced.trim().toUpperCase(Locale.ROOT));
                logger.info("Environment forced: " + environment);
                return environment;
            } catch (IllegalArgumentException e) {
                logger.warn("Invalid fjl.environment=" + forced + ", ignoring");
            }
        }

        // Dedicated server main is zombie.network.GameServer
        String command = System.getProperty("sun.java.command", "");
        if (command.contains("zombie.network.GameServer")
                || command.contains("zombie/network/GameServer")) {
            logger.info("Environment detected: SERVER (from sun.java.command)");
            return FJLEnvironment.SERVER;
        }
        if (command.contains("MainScreenState")
                || command.contains("zombie.gameStates")
                || command.contains("zombie/gameStates")) {
            logger.info("Environment detected: CLIENT (from sun.java.command)");
            return FJLEnvironment.CLIENT;
        }

        // Some rented/hosted Linux servers launch through the native PZ wrapper.
        // In that shape sun.java.command may not expose GameServer, while the
        // stock server JSON still supplies -Dname=<serverName>. Check this
        // before the generic zomboid.steam fallback, because dedicated servers
        // commonly run with -Dzomboid.steam=1 too.
        String serverName = System.getProperty("name");
        if (serverName != null && !serverName.isBlank()) {
            logger.info("Environment detected: SERVER (-Dname=" + serverName + ")");
            return FJLEnvironment.SERVER;
        }

        // Fallback: look for system properties set by launch scripts
        String steam = System.getProperty("zomboid.steam");
        if ("1".equals(steam)) {
            logger.info("Environment detected: CLIENT (zomboid.steam=1)");
            return FJLEnvironment.CLIENT;
        }

        // Integration tests and unknown hosts
        logger.warn("Environment could not be determined; using UNKNOWN");
        return FJLEnvironment.UNKNOWN;
    }

    private static String firstNonBlank(String... values) {
        for (String value : values) {
            if (value != null && !value.isBlank()) {
                return value;
            }
        }
        return null;
    }

    public FJLGameBuild detectGameBuild(Path gameRoot, Path zomboidHome) {
        var gameJar = StartupPayloadPolicy.locateGameJar(gameRoot);
        if (gameJar.isPresent()) {
            try {
                var build = GameBuildReader.read(gameJar.get());
                if (build.isPresent()) {
                    logger.info("Detected PZ build from " + gameJar.get() + ": " + build.get());
                    return build.get();
                }
            } catch (IOException e) {
                logger.warn("Could not identify the installed PZ JAR. Build-constrained plugins and hooks are unavailable.", e);
                return FJLGameBuild.unknown();
            }
        }

        for (Path directory : List.of(gameRoot, zomboidHome)) {
            Path versionFile = directory.resolve("version.txt");
            if (Files.isRegularFile(versionFile)) {
                try (var reader = Files.newBufferedReader(versionFile, StandardCharsets.UTF_8)) {
                    FJLGameBuild build = FJLGameBuild.parse(reader.readLine());
                    if (!build.equals(FJLGameBuild.unknown())) {
                        logger.info("Detected PZ build from " + versionFile + ": " + build);
                        return build;
                    }
                } catch (IOException e) {
                    logger.warn("Failed to read " + versionFile, e);
                }
            }
        }

        logger.warn("Could not detect PZ build. Build-constrained plugins and hooks are unavailable.");
        return FJLGameBuild.unknown();
    }
}
