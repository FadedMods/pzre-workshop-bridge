package com.fadedmods.fjl.installer.cmd;

import com.fadedmods.fjl.api.LoaderConstants;
import com.fadedmods.fjl.installer.FJLInstallerMain;
import com.fadedmods.fjl.installer.install.PzInstallDetector;
import com.fadedmods.fjl.installer.install.StartupPatcher;

import java.nio.file.Files;
import java.nio.file.Path;
import java.util.List;
import java.util.Map;

public final class UninstallCommand {

    public CommandResult execute(Map<String, String> opts) throws Exception {
        Path gameDir = StatusCommand.resolveGameDir(opts);
        PzInstallDetector.Detection det = new PzInstallDetector().detect(gameDir);
        if (!det.valid()) {
            return CommandResult.fail(FJLInstallerMain.EXIT_INVALID_TARGET, "uninstall", det.reason());
        }
        Path loaderDir = det.root().resolve(LoaderConstants.LOADER_DIR_NAME);
        det = StatusCommand.selectInstalledStartup(det, loaderDir);
        StartupPatcher patcher = new StartupPatcher(loaderDir.resolve("backups"));
        List<StartupPatcher.PatchResult> patches = patcher.removeAgent(det);
        CommandResult r = CommandResult.ok("uninstall", "Uninstalled FJL startup hooks");
        for (StartupPatcher.PatchResult p : patches) {
            r.file(p.action(), p.file().toString(), p.note());
        }
        Path agentJar = loaderDir.resolve(LoaderConstants.AGENT_JAR_NAME);
        if (Files.isRegularFile(agentJar)) {
            Files.delete(agentJar);
            r.file("deleted", agentJar.toString(), "agent jar removed");
        }
        Path nativeDll = loaderDir.resolve(LoaderConstants.NATIVE_AGENT_DLL_NAME);
        if (Files.isRegularFile(nativeDll)) {
            Files.delete(nativeDll);
            r.file("deleted", nativeDll.toString(), "native Windows bootstrap removed");
        }
        Path installKind = loaderDir.resolve("install-kind.txt");
        if (Files.isRegularFile(installKind)) {
            Files.delete(installKind);
            r.file("deleted", installKind.toString(), "installation type marker removed");
        }
        r.detail("note", "Plugin JARs under user Zomboid/mods are not removed");
        return r;
    }
}
