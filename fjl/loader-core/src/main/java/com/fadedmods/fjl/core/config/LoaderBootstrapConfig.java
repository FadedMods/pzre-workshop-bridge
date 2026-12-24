package com.fadedmods.fjl.core.config;

import com.fadedmods.fjl.api.LoaderConstants;

import java.nio.file.Files;
import java.nio.file.Path;
import java.nio.file.Paths;
import java.util.ArrayList;
import java.util.Arrays;
import java.util.List;
import java.util.Locale;
import java.util.regex.Matcher;
import java.util.regex.Pattern;

/**
 * Resolves bootstrap settings from agent args, system properties, and environment.
 */
public final class LoaderBootstrapConfig {

    private final Path gameRoot;
    private final Path zomboidHome;
    private final String profile;
    private final String serverName;
    private final boolean safeMode;
    private final boolean debug;
    private final boolean exportTransformed;
    private final boolean stalePayloadGuard;
    private final List<Path> extraPluginDirs;
    private final List<Path> workshopDirs;

    public LoaderBootstrapConfig(
            Path gameRoot,
            Path zomboidHome,
            String profile,
            String serverName,
            boolean safeMode,
            boolean debug,
            boolean exportTransformed,
            List<Path> extraPluginDirs,
            List<Path> workshopDirs
    ) {
        this(gameRoot, zomboidHome, profile, serverName, safeMode, debug, exportTransformed,
                extraPluginDirs, workshopDirs, true);
    }

    public LoaderBootstrapConfig(
            Path gameRoot, Path zomboidHome, String profile, String serverName,
            boolean safeMode, boolean debug, boolean exportTransformed,
            List<Path> extraPluginDirs, List<Path> workshopDirs, boolean stalePayloadGuard
    ) {
        this.gameRoot = gameRoot;
        this.zomboidHome = zomboidHome;
        this.profile = profile == null ? "default" : profile;
        this.serverName = serverName;
        this.safeMode = safeMode;
        this.debug = debug;
        this.exportTransformed = exportTransformed;
        this.stalePayloadGuard = stalePayloadGuard;
        this.extraPluginDirs = List.copyOf(extraPluginDirs);
        this.workshopDirs = List.copyOf(workshopDirs);
    }

    public static LoaderBootstrapConfig resolve(String agentArgs) {
        boolean debug = truthy(System.getProperty(LoaderConstants.PROP_DEBUG))
                || truthy(System.getenv(LoaderConstants.ENV_DEBUG))
                || containsArg(agentArgs, "debug=true");

        boolean safeMode = truthy(System.getProperty(LoaderConstants.PROP_SAFE_MODE))
                || truthy(System.getenv(LoaderConstants.ENV_SAFE_MODE))
                || containsArg(agentArgs, "safeMode=true");

        Path gameRoot = firstExistingPath(
                System.getProperty(LoaderConstants.PROP_GAME_ROOT),
                System.getenv(LoaderConstants.ENV_GAME_ROOT),
                System.getenv(LoaderConstants.ENV_PZ_GAME_DIR),
                argValue(agentArgs, "gameRoot"),
                installedAgentGameRoot(),
                System.getProperty("user.dir")
        );

        Path zomboidHome = firstPath(
                System.getProperty(LoaderConstants.PROP_ZOMBOID_HOME),
                System.getenv(LoaderConstants.ENV_ZOMBOID_HOME),
                argValue(agentArgs, "zomboidHome"),
                commandLineCachedir(),
                defaultZomboidHome()
        );

        if (Files.isRegularFile(zomboidHome.resolve(LoaderConstants.LOADER_DIR_NAME).resolve("safe-mode"))) {
            safeMode = true;
        }

        String profile = firstNonBlank(
                System.getProperty(LoaderConstants.PROP_PROFILE),
                System.getenv(LoaderConstants.ENV_PROFILE),
                argValue(agentArgs, "profile"),
                "default"
        );

        String serverName = firstNonBlank(
                System.getProperty(LoaderConstants.PROP_SERVER_NAME),
                argValue(agentArgs, "serverName"),
                null
        );

        boolean exportTransformed = truthy(System.getProperty(LoaderConstants.PROP_EXPORT_TRANSFORMED))
                || containsArg(agentArgs, "exportTransformed=true");

        String dirs = firstNonBlank(
                System.getProperty(LoaderConstants.PROP_PLUGIN_DIRS),
                argValue(agentArgs, "pluginDirs"),
                null
        );
        List<Path> extra = parsePathList(dirs);

        String workshopDirsValue = firstNonBlank(
                System.getProperty(LoaderConstants.PROP_WORKSHOP_DIRS),
                System.getenv(LoaderConstants.ENV_WORKSHOP_DIRS),
                argValue(agentArgs, "workshopDirs"),
                null
        );
        List<Path> workshopDirs = parsePathList(workshopDirsValue);

        // Disabling protection requires an explicit false; typos retain the safe default.
        boolean stalePayloadGuard = !"false".equalsIgnoreCase(firstNonBlank(
                System.getProperty(LoaderConstants.PROP_STALE_PAYLOAD_GUARD),
                System.getenv(LoaderConstants.ENV_STALE_PAYLOAD_GUARD),
                argValue(agentArgs, "stalePayloadGuard"), "true"));

        return new LoaderBootstrapConfig(gameRoot, zomboidHome, profile, serverName, safeMode, debug,
                exportTransformed, extra, workshopDirs, stalePayloadGuard);
    }

    private static String defaultZomboidHome() {
        String home = System.getProperty("user.home");
        if (home == null) {
            home = ".";
        }
        return Paths.get(home, "Zomboid").toString();
    }

    private static String installedAgentGameRoot() {
        try {
            var source = LoaderBootstrapConfig.class.getProtectionDomain().getCodeSource();
            if (source == null) {
                return null;
            }
            Path location = Paths.get(source.getLocation().toURI()).toAbsolutePath().normalize();
            Path loaderDir = Files.isRegularFile(location) ? location.getParent() : null;
            if (loaderDir != null && loaderDir.getFileName() != null
                    && LoaderConstants.LOADER_DIR_NAME.equalsIgnoreCase(loaderDir.getFileName().toString())) {
                Path root = loaderDir.getParent();
                return root == null ? null : root.toString();
            }
        } catch (Exception e) {
            System.err.println("[FJL] Failed to derive game root from agent location");
            e.printStackTrace(System.err);
        }
        return null;
    }

    private static String commandLineCachedir() {
        try {
            String[] arguments = ProcessHandle.current().info().arguments().orElse(null);
            String cachedir = commandLineCachedir(arguments);
            if (cachedir != null) {
                return cachedir;
            }
        } catch (RuntimeException ignored) {
            // Some restricted hosts do not expose process arguments. Fall back to the JVM command string.
        }
        return commandLineCachedir(System.getProperty("sun.java.command", ""));
    }

    static String commandLineCachedir(String[] arguments) {
        if (arguments == null) {
            return null;
        }
        for (int i = 0; i < arguments.length; i++) {
            String argument = arguments[i];
            if (argument == null) {
                continue;
            }
            if (argument.equalsIgnoreCase("-cachedir") && i + 1 < arguments.length) {
                return unquote(arguments[i + 1]);
            }
            if (argument.regionMatches(true, 0, "-cachedir=", 0, "-cachedir=".length())) {
                return unquote(argument.substring("-cachedir=".length()));
            }
        }
        return null;
    }

    static String commandLineCachedir(String command) {
        if (command == null || command.isBlank()) {
            return null;
        }
        Matcher matcher = Pattern.compile(
                        "(?:^|\\s)-cachedir(?:=|\\s+)(?:\"([^\"]+)\"|'([^']+)'|(\\S+))",
                        Pattern.CASE_INSENSITIVE)
                .matcher(command);
        if (!matcher.find()) {
            return null;
        }
        if (matcher.group(1) != null) {
            return matcher.group(1);
        }
        return matcher.group(2) != null ? matcher.group(2) : matcher.group(3);
    }

    private static String unquote(String value) {
        if (value == null) {
            return null;
        }
        String trimmed = value.trim();
        if (trimmed.length() >= 2 && ((trimmed.startsWith("\"") && trimmed.endsWith("\""))
                || (trimmed.startsWith("'") && trimmed.endsWith("'")))) {
            return trimmed.substring(1, trimmed.length() - 1);
        }
        return trimmed;
    }

    private static List<Path> parsePathList(String value) {
        List<Path> paths = new ArrayList<>();
        if (value == null) {
            return paths;
        }
        for (String part : value.split(Pattern.quote(java.io.File.pathSeparator))) {
            if (!part.isBlank()) {
                paths.add(Paths.get(part.trim()));
            }
        }
        return paths;
    }

    private static Path firstExistingPath(String... candidates) {
        Path fallback = Paths.get(".").toAbsolutePath().normalize();
        for (String c : candidates) {
            if (c == null || c.isBlank()) {
                continue;
            }
            Path p = Paths.get(c).toAbsolutePath().normalize();
            if (Files.isDirectory(p)) {
                return p;
            }
            fallback = p;
        }
        return fallback;
    }

    private static Path firstPath(String... candidates) {
        for (String c : candidates) {
            if (c != null && !c.isBlank()) {
                return Paths.get(c).toAbsolutePath().normalize();
            }
        }
        return Paths.get(defaultZomboidHome()).toAbsolutePath().normalize();
    }

    private static String firstNonBlank(String... values) {
        for (String v : values) {
            if (v != null && !v.isBlank()) {
                return v.trim();
            }
        }
        return null;
    }

    private static boolean truthy(String value) {
        if (value == null) {
            return false;
        }
        String v = value.trim().toLowerCase(Locale.ROOT);
        return v.equals("1") || v.equals("true") || v.equals("yes") || v.equals("on");
    }

    private static boolean containsArg(String agentArgs, String token) {
        if (agentArgs == null || agentArgs.isBlank()) {
            return false;
        }
        return Arrays.asList(agentArgs.split(",")).stream()
                .map(String::trim)
                .anyMatch(token::equalsIgnoreCase);
    }

    private static String argValue(String agentArgs, String key) {
        if (agentArgs == null || agentArgs.isBlank()) {
            return null;
        }
        for (String part : agentArgs.split(",")) {
            String p = part.trim();
            int eq = p.indexOf('=');
            if (eq > 0 && p.substring(0, eq).equalsIgnoreCase(key)) {
                return p.substring(eq + 1).trim();
            }
        }
        return null;
    }

    public Path getGameRoot() {
        return gameRoot;
    }

    public Path getZomboidHome() {
        return zomboidHome;
    }

    public String getProfile() {
        return profile;
    }

    public String getServerName() {
        return serverName;
    }

    public boolean isSafeMode() {
        return safeMode;
    }

    public boolean isDebug() {
        return debug;
    }

    public boolean isExportTransformed() {
        return exportTransformed;
    }

    public boolean isStalePayloadGuard() {
        return stalePayloadGuard;
    }

    public List<Path> getExtraPluginDirs() {
        return extraPluginDirs;
    }

    public List<Path> getWorkshopDirs() {
        return workshopDirs;
    }

    public Path getLoaderHome() {
        return zomboidHome.resolve(LoaderConstants.LOADER_DIR_NAME);
    }
}
