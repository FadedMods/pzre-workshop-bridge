package com.fadedmods.fjl.installer.cmd;

import com.fadedmods.fjl.api.LoaderConstants;
import com.fadedmods.fjl.installer.FJLInstallerMain;
import com.fadedmods.fjl.installer.install.InstallerFileOps;
import com.fadedmods.fjl.installer.install.PzInstallDetector;
import com.fadedmods.fjl.installer.install.StartupPatcher;

import java.nio.charset.StandardCharsets;
import java.nio.file.Files;
import java.nio.file.Path;
import java.util.List;
import java.util.Map;

public final class InstallClientCommand {

    public CommandResult execute(Map<String, String> opts) throws Exception {
        return execute(opts, false, false);
    }

    public CommandResult executeMacOS(Map<String, String> opts) throws Exception {
        return execute(opts, true, false);
    }

    public CommandResult executeLinux(Map<String, String> opts) throws Exception {
        return execute(opts, false, true);
    }

    private CommandResult execute(Map<String, String> opts, boolean requireMacOS, boolean requireLinux) throws Exception {
        String command = requireMacOS ? "install-client-macos"
                : requireLinux ? "install-client-linux" : "install-client";
        Path gameDir = StatusCommand.resolveGameDir(opts).toAbsolutePath().normalize();
        PzInstallDetector detector = new PzInstallDetector();
        PzInstallDetector.Detection det = detector.detect(gameDir);
        if (!det.valid()) {
            return CommandResult.fail(FJLInstallerMain.EXIT_INVALID_TARGET, command,
                    det.reason() + ". Automatic Steam detection found no usable client; "
                            + "pass --game-dir <path> for a nonstandard installation");
        }
        // Detection normalizes a selected macOS .app to its enclosing Steam game directory.
        gameDir = det.root();

        Path agentSource = resolveAgentJar(opts);
        if (agentSource == null || !Files.isRegularFile(agentSource)) {
            return CommandResult.fail(FJLInstallerMain.EXIT_FAILED, command,
                    "Agent JAR not found. Pass --agent-jar <path>");
        }
        boolean macOS = det.kind() == PzInstallDetector.Kind.CLIENT_MACOS;
        if (requireMacOS && !macOS) {
            return CommandResult.fail(FJLInstallerMain.EXIT_INVALID_TARGET, command,
                    "No verified Project Zomboid macOS .app bundle was found");
        }
        if (requireLinux && det.kind() != PzInstallDetector.Kind.CLIENT_LINUX) {
            boolean hasLinuxClientLauncher = !detector.selectClientLinux(det).startupJsonFiles().isEmpty()
                    || !detector.selectClientLinux(det).startupShFiles().isEmpty();
            if (!hasLinuxClientLauncher) {
                return CommandResult.fail(FJLInstallerMain.EXIT_INVALID_TARGET, command,
                        "No verified Project Zomboid Linux client launcher was found");
            }
        }
        boolean linux = requireLinux;
        det = macOS ? detector.selectClientMacOS(det)
                : linux ? detector.selectClientLinux(det) : detector.selectClientWindows(det);
        if (det.startupJsonFiles().isEmpty() && det.startupBatFiles().isEmpty()
                && det.startupShFiles().isEmpty() && det.startupPlistFiles().isEmpty()) {
            return CommandResult.fail(FJLInstallerMain.EXIT_INVALID_TARGET, command,
                    "No verified client startup file was found for this platform");
        }

        Path loaderDir = gameDir.resolve(LoaderConstants.LOADER_DIR_NAME);
        Path pluginsDir = loaderDir.resolve("plugins");
        Files.createDirectories(pluginsDir);
        Path agentDest = loaderDir.resolve(LoaderConstants.AGENT_JAR_NAME);
        Path nativeDest = loaderDir.resolve(LoaderConstants.NATIVE_AGENT_DLL_NAME);
        Path nativeSource = null;
        if (!macOS && !linux) {
            nativeSource = resolveNativeDll(opts);
            if (nativeSource == null || !Files.isRegularFile(nativeSource)) {
                return CommandResult.fail(FJLInstallerMain.EXIT_FAILED, command,
                        "Windows native bootstrap DLL not found. Pass --native-dll <path>");
            }
        }
        boolean replacingAgent = Files.isRegularFile(agentDest);
        boolean replacingNative = Files.isRegularFile(nativeDest);

        StartupPatcher patcher = new StartupPatcher(loaderDir.resolve("backups"));
        List<StartupPatcher.PatchResult> patches = patcher.installAgent(
                det, agentDest, macOS || linux ? null : nativeDest);
        try {
            InstallerFileOps.copyAtomically(agentSource, agentDest);
            if (!macOS && !linux && nativeSource != null) {
                InstallerFileOps.copyAtomically(nativeSource, nativeDest);
            }
            Files.writeString(loaderDir.resolve("install-kind.txt"),
                    macOS ? "CLIENT_MACOS\n" : linux ? "CLIENT_LINUX\n" : "CLIENT_WINDOWS\n",
                    StandardCharsets.UTF_8);
        } catch (Exception e) {
            var rollback = StartupPatcher.rollback(patches);
            if (rollback != null) {
                e.addSuppressed(rollback);
            }
            throw e;
        }

        CommandResult result = CommandResult.ok(command, "Installed FJL client loader");
        result.file(replacingAgent ? "modified" : "created", agentDest.toString(), "agent jar");
        if (!macOS && !linux) {
            result.file(replacingNative ? "modified" : "created", nativeDest.toString(), "native Windows bootstrap");
        }
        result.file("created", pluginsDir.toString(), "plugins directory");

        for (StartupPatcher.PatchResult p : patches) {
            result.file(p.action(), p.file().toString(), p.note());
            if (p.backup() != null) {
                result.file("backup", p.backup().toString(), "backup of " + p.file().getFileName());
            }
        }
        addTakeoverDetails(result, patches);
        result.detail("gameDir", gameDir.toString());
        result.detail("agentJar", agentDest.toString());
        result.detail("platform", macOS ? "macOS" : linux ? "Linux" : "Windows");
        BridgeUpgrade.updateExisting(opts, result);
        return result;
    }

    static void addTakeoverDetails(CommandResult result, List<StartupPatcher.PatchResult> patches) {
        if (patches.stream().anyMatch(p -> p.note() != null && p.note().contains("ZombieBuddy"))) {
            result.detail("zombieBuddyStartupTakeover", true);
            result.detail("externalStartupOptions", "Game startup files now use FJL. If Steam Launch Options or your "
                    + "host panel still contains -agentlib:zbNative, -agentpath:.../zbNative.dll, or "
                    + "-javaagent:.../ZombieBuddy.jar, remove that separate setting before restarting.");
        }
    }

    static Path resolveAgentJar(Map<String, String> opts) {
        if (opts.containsKey("agent-jar")) {
            return Path.of(opts.get("agent-jar"));
        }
        // Search relative to cwd / release
        Path[] candidates = {
                Path.of("release", LoaderConstants.AGENT_JAR_NAME),
                Path.of(LoaderConstants.LOADER_DIR_NAME, LoaderConstants.AGENT_JAR_NAME),
                Path.of("loader-agent", "build", "libs", "loader-agent-" + LoaderConstants.VERSION + ".jar"),
                Path.of(LoaderConstants.AGENT_JAR_NAME),
                besideRunningInstaller(LoaderConstants.LOADER_DIR_NAME, LoaderConstants.AGENT_JAR_NAME),
                besideRunningInstaller(LoaderConstants.AGENT_JAR_NAME)
        };
        for (Path c : candidates) {
            if (Files.isRegularFile(c)) {
                return c.toAbsolutePath().normalize();
            }
        }
        // versioned release name
        Path release = Path.of("release");
        if (Files.isDirectory(release)) {
            try (var s = Files.list(release)) {
                return s.filter(p -> p.getFileName().toString().startsWith("FadedJavaLoader-Agent")
                                && p.getFileName().toString().endsWith(".jar"))
                        .findFirst()
                        .orElse(null);
            } catch (Exception e) {
                return null;
            }
        }
        return null;
    }

    static Path resolveNativeDll(Map<String, String> opts) {
        if (opts.containsKey("native-dll")) {
            return Path.of(opts.get("native-dll"));
        }
        Path[] candidates = {
                Path.of("release", LoaderConstants.NATIVE_AGENT_DLL_NAME),
                Path.of(LoaderConstants.LOADER_DIR_NAME, LoaderConstants.NATIVE_AGENT_DLL_NAME),
                Path.of(LoaderConstants.NATIVE_AGENT_DLL_NAME),
                besideRunningInstaller(LoaderConstants.LOADER_DIR_NAME, LoaderConstants.NATIVE_AGENT_DLL_NAME),
                besideRunningInstaller(LoaderConstants.NATIVE_AGENT_DLL_NAME)
        };
        for (Path c : candidates) {
            if (Files.isRegularFile(c)) {
                return c.toAbsolutePath().normalize();
            }
        }
        return null;
    }

    static Path besideRunningInstaller(String... relative) {
        try {
            var source = InstallClientCommand.class.getProtectionDomain().getCodeSource();
            if (source == null) {
                return Path.of("__fjl_no_code_source__");
            }
            Path location = Path.of(source.getLocation().toURI()).toAbsolutePath().normalize();
            Path base = Files.isRegularFile(location) ? location.getParent() : location;
            return base.resolve(Path.of("", relative));
        } catch (Exception e) {
            System.err.println("[WARN] Failed to locate agent beside installer JAR");
            e.printStackTrace(System.err);
            return Path.of("__fjl_invalid_installer_location__");
        }
    }
}
