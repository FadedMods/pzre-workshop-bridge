package com.fadedmods.fjl.installer.cmd;

import com.fadedmods.fjl.api.LoaderConstants;
import com.fadedmods.fjl.installer.FJLInstallerMain;
import com.fadedmods.fjl.installer.install.PzInstallDetector;
import com.fadedmods.fjl.installer.install.StartupPatcher;

import java.nio.file.Files;
import java.nio.file.Path;
import java.util.Map;

public final class VerifyCommand {

    public CommandResult execute(Map<String, String> opts) throws Exception {
        Path gameDir = StatusCommand.resolveGameDir(opts);
        PzInstallDetector.Detection det = new PzInstallDetector().detect(gameDir);
        if (!det.valid()) {
            return CommandResult.fail(FJLInstallerMain.EXIT_INVALID_TARGET, "verify", det.reason());
        }
        Path loaderDir = det.root().resolve(LoaderConstants.LOADER_DIR_NAME);
        det = StatusCommand.selectInstalledStartup(det, loaderDir);
        Path agentJar = loaderDir.resolve(LoaderConstants.AGENT_JAR_NAME);
        Path nativeDll = loaderDir.resolve(LoaderConstants.NATIVE_AGENT_DLL_NAME);
        boolean nativeRequired = (det.kind() == PzInstallDetector.Kind.CLIENT_WINDOWS
                || det.kind() == PzInstallDetector.Kind.SERVER_WINDOWS)
                && !det.startupJsonFiles().isEmpty();
        if (!Files.isRegularFile(agentJar)) {
            return CommandResult.fail(FJLInstallerMain.EXIT_NOT_INSTALLED, "verify", "Agent JAR missing");
        }
        if (nativeRequired && !Files.isRegularFile(nativeDll)) {
            return CommandResult.fail(FJLInstallerMain.EXIT_NEEDS_REPAIR, "verify",
                    "Windows native bootstrap DLL missing");
        }
        StartupPatcher patcher = new StartupPatcher(loaderDir.resolve("backups"));
        boolean any = false;
        CommandResult r = CommandResult.ok("verify", "Verification complete");
        for (Path f : det.startupJsonFiles()) {
            boolean has = patcher.hasAgent(f, agentJar, nativeRequired ? nativeDll : null);
            any |= has;
            r.file(has ? "ok" : "missing-agent", f.toString(), null);
        }
        for (Path f : det.startupBatFiles()) {
            boolean has = patcher.hasAgent(f, agentJar);
            any |= has;
            // bats are optional if json is the primary launch path
            r.file(has ? "ok" : "missing-agent", f.toString(), null);
        }
        for (Path f : det.startupShFiles()) {
            boolean has = patcher.hasAgent(f, agentJar);
            any |= has;
            r.file(has ? "ok" : "missing-agent", f.toString(), null);
        }
        for (Path f : det.startupPlistFiles()) {
            boolean has = patcher.hasAgent(f, agentJar);
            any |= has;
            r.file(has ? "ok" : "missing-agent", f.toString(), "macOS JVMOptions");
        }
        if (!any) {
            return CommandResult.fail(FJLInstallerMain.EXIT_NEEDS_REPAIR, "verify",
                    "No startup file contains the FJL javaagent argument");
        }
        r.detail("agentJar", agentJar.toString());
        r.detail("nativeAgentDll", nativeDll.toString());
        r.detail("nativeAgentRequired", nativeRequired);
        r.detail("startupPatched", any);
        return r;
    }
}
