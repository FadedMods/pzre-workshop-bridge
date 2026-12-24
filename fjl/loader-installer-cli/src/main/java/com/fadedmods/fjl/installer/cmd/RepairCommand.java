package com.fadedmods.fjl.installer.cmd;

import com.fadedmods.fjl.api.LoaderConstants;
import com.fadedmods.fjl.installer.FJLInstallerMain;
import com.fadedmods.fjl.installer.install.PzInstallDetector;
import com.fadedmods.fjl.installer.install.InstallerFileOps;
import com.fadedmods.fjl.installer.install.StartupPatcher;

import java.nio.file.Files;
import java.nio.file.Path;
import java.util.List;
import java.util.Map;

public final class RepairCommand {

    public CommandResult execute(Map<String, String> opts) throws Exception {
        Path gameDir = StatusCommand.resolveGameDir(opts);
        PzInstallDetector.Detection det = new PzInstallDetector().detect(gameDir);
        if (!det.valid()) {
            return CommandResult.fail(FJLInstallerMain.EXIT_INVALID_TARGET, "repair", det.reason());
        }
        Path loaderDir = det.root().resolve(LoaderConstants.LOADER_DIR_NAME);
        det = StatusCommand.selectInstalledStartup(det, loaderDir);
        Path agentJar = loaderDir.resolve(LoaderConstants.AGENT_JAR_NAME);
        Path nativeDll = loaderDir.resolve(LoaderConstants.NATIVE_AGENT_DLL_NAME);
        boolean nativeRequired = (det.kind() == PzInstallDetector.Kind.CLIENT_WINDOWS
                || det.kind() == PzInstallDetector.Kind.SERVER_WINDOWS)
                && !det.startupJsonFiles().isEmpty();
        if (!Files.isRegularFile(agentJar)) {
            // try re-copy from --agent-jar
            Path src = InstallClientCommand.resolveAgentJar(opts);
            if (src == null || !Files.isRegularFile(src)) {
                return CommandResult.fail(FJLInstallerMain.EXIT_NOT_INSTALLED, "repair",
                        "Agent JAR missing and no --agent-jar provided");
            }
            Files.createDirectories(agentJar.getParent());
            InstallerFileOps.copyAtomically(src, agentJar);
        }
        if (nativeRequired && !Files.isRegularFile(nativeDll)) {
            Path src = InstallClientCommand.resolveNativeDll(opts);
            if (src == null || !Files.isRegularFile(src)) {
                return CommandResult.fail(FJLInstallerMain.EXIT_NOT_INSTALLED, "repair",
                        "Windows native bootstrap DLL missing and no --native-dll provided");
            }
            Files.createDirectories(nativeDll.getParent());
            InstallerFileOps.copyAtomically(src, nativeDll);
        }
        StartupPatcher patcher = new StartupPatcher(loaderDir.resolve("backups"));
        List<StartupPatcher.PatchResult> patches = patcher.installAgent(det, agentJar, nativeRequired ? nativeDll : null);
        CommandResult r = CommandResult.ok("repair", "Repair complete");
        for (StartupPatcher.PatchResult p : patches) {
            r.file(p.action(), p.file().toString(), p.note());
        }
        InstallClientCommand.addTakeoverDetails(r, patches);
        if (!opts.containsKey("server-dir") || opts.containsKey("zomboid-home")
                || System.getProperty(LoaderConstants.PROP_ZOMBOID_HOME) != null
                || System.getenv(LoaderConstants.ENV_ZOMBOID_HOME) != null) {
            BridgeUpgrade.updateExisting(opts, r);
        }
        return r;
    }
}
