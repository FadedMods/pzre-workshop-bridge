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

public final class InstallServerCommand {

    public enum Platform { WINDOWS, LINUX }

    private final Platform platform;
    private final boolean hostedLauncher;

    public InstallServerCommand(Platform platform) {
        this(platform, false);
    }

    private InstallServerCommand(Platform platform, boolean hostedLauncher) {
        this.platform = platform;
        this.hostedLauncher = hostedLauncher;
    }

    public static InstallServerCommand hostedLinux() {
        return new InstallServerCommand(Platform.LINUX, true);
    }

    public CommandResult execute(Map<String, String> opts) throws Exception {
        String cmd = hostedLauncher ? "install-server-hosted"
                : platform == Platform.WINDOWS ? "install-server-windows" : "install-server-linux";
        if (!opts.containsKey("server-dir")) {
            return CommandResult.fail(FJLInstallerMain.EXIT_USAGE, cmd, "Missing --server-dir");
        }
        Path serverDir = Path.of(opts.get("server-dir")).toAbsolutePath().normalize();
        PzInstallDetector detector = new PzInstallDetector();
        PzInstallDetector.Detection det = detector.detect(serverDir);
        if (!det.valid()) {
            return CommandResult.fail(FJLInstallerMain.EXIT_INVALID_TARGET, cmd, det.reason());
        }
        Path agentSource = InstallClientCommand.resolveAgentJar(opts);
        if (agentSource == null || !Files.isRegularFile(agentSource)) {
            return CommandResult.fail(FJLInstallerMain.EXIT_FAILED, cmd, "Agent JAR not found. Pass --agent-jar <path>");
        }
        det = hostedLauncher ? detector.selectServerHosted(det)
                : platform == Platform.WINDOWS ? detector.selectServerWindows(det) : detector.selectServerLinux(det);
        boolean noStartup = det.startupJsonFiles().isEmpty()
                && det.startupBatFiles().isEmpty()
                && det.startupShFiles().isEmpty();
        if (noStartup) {
            return CommandResult.fail(FJLInstallerMain.EXIT_INVALID_TARGET, cmd,
                    hostedLauncher
                            ? "No ProjectZomboid64.json hosted-server launch configuration was found"
                            : "No verified " + platform + " dedicated-server startup file was found");
        }

        Path loaderDir = serverDir.resolve(LoaderConstants.LOADER_DIR_NAME);
        Files.createDirectories(loaderDir.resolve("plugins"));
        Path agentDest = loaderDir.resolve(LoaderConstants.AGENT_JAR_NAME);
        Path nativeDest = loaderDir.resolve(LoaderConstants.NATIVE_AGENT_DLL_NAME);
        Path nativeSource = null;
        boolean nativeRequired = platform == Platform.WINDOWS && !det.startupJsonFiles().isEmpty();
        if (nativeRequired) {
            nativeSource = InstallClientCommand.resolveNativeDll(opts);
            if (nativeSource == null || !Files.isRegularFile(nativeSource)) {
                return CommandResult.fail(FJLInstallerMain.EXIT_FAILED, cmd,
                        "Windows native bootstrap DLL not found. Pass --native-dll <path>");
            }
        }
        boolean replacingAgent = Files.isRegularFile(agentDest);
        boolean replacingNative = Files.isRegularFile(nativeDest);

        StartupPatcher patcher = new StartupPatcher(loaderDir.resolve("backups"));
        List<StartupPatcher.PatchResult> patches = patcher.installAgent(det, agentDest, nativeRequired ? nativeDest : null);
        try {
            InstallerFileOps.copyAtomically(agentSource, agentDest);
            if (nativeRequired && nativeSource != null) {
                InstallerFileOps.copyAtomically(nativeSource, nativeDest);
            }
            Files.writeString(loaderDir.resolve("install-kind.txt"),
                    (platform == Platform.WINDOWS ? "SERVER_WINDOWS" : "SERVER_LINUX") + "\n",
                    StandardCharsets.UTF_8);
        } catch (Exception e) {
            var rollback = StartupPatcher.rollback(patches);
            if (rollback != null) {
                e.addSuppressed(rollback);
            }
            throw e;
        }

        CommandResult result = CommandResult.ok(cmd, "Installed FJL server loader (" + platform + ")");
        result.file(replacingAgent ? "modified" : "created", agentDest.toString(), "agent jar");
        if (nativeRequired) {
            result.file(replacingNative ? "modified" : "created", nativeDest.toString(), "native Windows bootstrap");
        }

        for (StartupPatcher.PatchResult p : patches) {
            result.file(p.action(), p.file().toString(), p.note());
            if (p.backup() != null) {
                result.file("backup", p.backup().toString(), null);
            }
        }
        result.detail("serverDir", serverDir.toString());
        result.detail("platform", platform.name());
        result.detail("launcher", hostedLauncher ? "HOSTED_JSON" : "AUTO");
        result.detail("preflight", "OK");
        InstallClientCommand.addTakeoverDetails(result, patches);
        if (opts.containsKey("zomboid-home") || System.getProperty(LoaderConstants.PROP_ZOMBOID_HOME) != null
                || System.getenv(LoaderConstants.ENV_ZOMBOID_HOME) != null) {
            BridgeUpgrade.updateExisting(opts, result);
        } else {
            result.detail("bridgeUpgrade", "Pass --zomboid-home <server cache directory> to refresh the existing bridge");
        }
        return result;
    }
}
