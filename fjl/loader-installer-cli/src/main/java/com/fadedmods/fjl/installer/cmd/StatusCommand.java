package com.fadedmods.fjl.installer.cmd;

import com.fadedmods.fjl.api.LoaderConstants;
import com.fadedmods.fjl.installer.FJLInstallerMain;
import com.fadedmods.fjl.installer.install.PzInstallDetector;
import com.fadedmods.fjl.installer.install.PzInstallLocator;
import com.fadedmods.fjl.installer.install.StartupPatcher;

import java.nio.file.Files;
import java.nio.file.Path;
import java.nio.charset.StandardCharsets;
import java.util.Map;

public final class StatusCommand {

    public CommandResult execute(Map<String, String> opts) throws Exception {
        Path gameDir = resolveGameDir(opts);
        PzInstallDetector.Detection det = new PzInstallDetector().detect(gameDir);
        CommandResult r = CommandResult.ok("status", det.valid() ? "Valid PZ installation" : "Invalid target");
        r.detail("valid", det.valid());
        r.detail("kind", det.kind().name());
        r.detail("root", det.root() != null ? det.root().toString() : null);
        r.detail("reason", det.reason());
        r.detail("loaderVersion", LoaderConstants.VERSION);

        if (!det.valid()) {
            return CommandResult.fail(FJLInstallerMain.EXIT_INVALID_TARGET, "status", det.reason())
                    .detail("valid", false);
        }

        Path agentDir = det.root().resolve(LoaderConstants.LOADER_DIR_NAME);
        det = selectInstalledStartup(det, agentDir);
        Path agentJar = agentDir.resolve(LoaderConstants.AGENT_JAR_NAME);
        Path nativeDll = agentDir.resolve(LoaderConstants.NATIVE_AGENT_DLL_NAME);
        boolean agentPresent = Files.isRegularFile(agentJar);
        boolean nativeRequired = (det.kind() == PzInstallDetector.Kind.CLIENT_WINDOWS
                || det.kind() == PzInstallDetector.Kind.SERVER_WINDOWS)
                && !det.startupJsonFiles().isEmpty();
        boolean nativePresent = Files.isRegularFile(nativeDll);
        r.detail("agentPresent", agentPresent);
        r.detail("agentPath", agentJar.toString());
        r.detail("nativeAgentRequired", nativeRequired);
        r.detail("nativeAgentPresent", nativePresent);
        r.detail("nativeAgentPath", nativeDll.toString());

        boolean anyAgentArg = false;
        StartupPatcher patcher = new StartupPatcher(agentDir.resolve("backups"));
        for (Path f : det.startupJsonFiles()) {
            boolean has = patcher.hasAgent(f, agentJar, nativeRequired ? nativeDll : null);
            anyAgentArg |= has;
            r.file(has ? "has-agent" : "missing-agent", f.toString(), null);
        }
        for (Path f : det.startupBatFiles()) {
            boolean has = patcher.hasAgent(f, agentJar);
            anyAgentArg |= has;
            r.file(has ? "has-agent" : "missing-agent", f.toString(), null);
        }
        for (Path f : det.startupShFiles()) {
            boolean has = patcher.hasAgent(f, agentJar);
            anyAgentArg |= has;
            r.file(has ? "has-agent" : "missing-agent", f.toString(), null);
        }
        for (Path f : det.startupPlistFiles()) {
            boolean has = patcher.hasAgent(f, agentJar);
            anyAgentArg |= has;
            r.file(has ? "has-agent" : "missing-agent", f.toString(), "macOS JVMOptions");
        }
        r.detail("agentArgumentPresent", anyAgentArg);
        r.detail("installed", agentPresent && (!nativeRequired || nativePresent) && anyAgentArg);
        if (nativeRequired && agentPresent && !nativePresent) {
            return CommandResult.fail(FJLInstallerMain.EXIT_NEEDS_REPAIR, "status",
                            "FJL native Windows bootstrap DLL is missing")
                    .detail("installed", false)
                    .detail("agentPresent", true)
                    .detail("nativeAgentRequired", true)
                    .detail("nativeAgentPresent", false)
                    .detail("agentArgumentPresent", anyAgentArg);
        }
        if (agentPresent && !anyAgentArg) {
            return CommandResult.fail(FJLInstallerMain.EXIT_NEEDS_REPAIR, "status",
                            "Agent files present but startup argument missing (Steam update?)")
                    .detail("installed", false)
                    .detail("agentPresent", true)
                    .detail("agentArgumentPresent", false);
        }
        if (!agentPresent) {
            return CommandResult.fail(FJLInstallerMain.EXIT_NOT_INSTALLED, "status", "FJL not installed")
                    .detail("installed", false);
        }
        return r;
    }

    static Path resolveGameDir(Map<String, String> opts) {
        if (opts.containsKey("game-dir")) {
            return Path.of(opts.get("game-dir"));
        }
        if (opts.containsKey("server-dir")) {
            return Path.of(opts.get("server-dir"));
        }
        String env = System.getenv("PZ_GAME_DIR");
        if (env != null && !env.isBlank()) {
            return Path.of(env);
        }
        Path current = Path.of(System.getProperty("user.dir", ".")).toAbsolutePath().normalize();
        if (new PzInstallDetector().detect(current).valid()) {
            return current;
        }
        return new PzInstallLocator().locate().orElse(current);
    }

    static PzInstallDetector.Detection selectInstalledStartup(
            PzInstallDetector.Detection detection, Path loaderDir) {
        Path marker = loaderDir.resolve("install-kind.txt");
        if (!Files.isRegularFile(marker)) {
            return detection;
        }
        try {
            String kind = Files.readString(marker, StandardCharsets.UTF_8).trim();
            PzInstallDetector detector = new PzInstallDetector();
            return switch (kind) {
                case "CLIENT_WINDOWS" -> detector.selectClientWindows(detection);
                case "CLIENT_MACOS" -> detector.selectClientMacOS(detection);
                case "CLIENT_LINUX" -> detector.selectClientLinux(detection);
                case "SERVER_WINDOWS" -> detector.selectServerWindows(detection);
                case "SERVER_LINUX" -> detector.selectServerLinux(detection);
                default -> detection;
            };
        } catch (Exception e) {
            System.err.println("[WARN] Failed reading FJL install-kind marker " + marker);
            e.printStackTrace(System.err);
            return detection;
        }
    }
}
