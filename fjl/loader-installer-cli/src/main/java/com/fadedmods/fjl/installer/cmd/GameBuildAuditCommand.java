package com.fadedmods.fjl.installer.cmd;

import com.fadedmods.fjl.api.FJLEnvironment;
import com.fadedmods.fjl.api.FJLGameBuild;
import com.fadedmods.fjl.core.compat.GameHookPreflight;
import com.fadedmods.fjl.core.config.LoaderBootstrapConfig;
import com.fadedmods.fjl.core.util.HashUtil;
import com.fadedmods.fjl.installer.InstallerStderrLogger;
import com.fadedmods.fjl.installer.install.PzInstallDetector;
import com.fadedmods.fjl.transform.InstalledClassOverrideStage;
import com.fadedmods.fjl.transform.StartupPayloadPolicy;
import com.fadedmods.fjl.transform.compat.CompatibilityRegistry;
import com.fadedmods.fjl.transform.compat.GameBuildReader;
import com.fadedmods.fjl.transform.compat.GameJarDiff;

import java.nio.file.Path;
import java.util.Locale;
import java.util.Map;

/** Offline release check for stock Java changes and effective loader hook targets. */
public final class GameBuildAuditCommand {
    public CommandResult execute(Map<String, String> opts) throws Exception {
        if (!opts.containsKey("game-dir")) {
            return CommandResult.fail(2, "audit-build", "Required: --game-dir <path>");
        }
        var detection = new PzInstallDetector().detect(Path.of(opts.get("game-dir")));
        Path gameJar = detection.projectZomboidJar();
        if (gameJar == null) {
            return CommandResult.fail(2, "audit-build", "No installed Project Zomboid JAR at " + detection.root());
        }
        var logger = new InstallerStderrLogger().getChild("audit-build");
        var build = GameBuildReader.readForReport(gameJar, logger).orElseGet(FJLGameBuild::unknown);
        var side = FJLEnvironment.valueOf(opts.getOrDefault("side", "CLIENT").toUpperCase(Locale.ROOT));
        if (side == FJLEnvironment.UNKNOWN) {
            throw new IllegalArgumentException("Expected CLIENT or SERVER");
        }

        var policy = StartupPayloadPolicy.create(detection.root(), LoaderBootstrapConfig.resolve(null).isStalePayloadGuard(), logger);
        var overrides = new InstalledClassOverrideStage(logger, detection.root(), policy);
        var profile = CompatibilityRegistry.load(logger, build, detection.root());
        var checks = GameHookPreflight.inspect(gameJar, profile, side, overrides, logger);
        boolean compatible = !build.equals(FJLGameBuild.unknown()) && !checks.isEmpty()
                && checks.stream().noneMatch(check -> check.required() && !check.compatible());
        CommandResult result = (compatible
                ? CommandResult.ok("audit-build", "Loader hook preflight passed")
                : CommandResult.fail(6, "audit-build", "Could not verify required loader hooks"))
                .detail("gameJar", gameJar.toString()).detail("build", build.getRaw())
                .detail("side", side.name()).detail("profile", profile.getMatchedBuild())
                .detail("gameHooks", checks).detail("startupPayloadGuard", policy.diagnostics());
        result.file("read", gameJar.toString(), build.getRaw() + ", profile " + profile.getMatchedBuild());
        if (opts.containsKey("baseline-jar")) {
            Path baseline = Path.of(opts.get("baseline-jar")).toAbsolutePath().normalize();
            var previous = GameBuildReader.readForReport(baseline, logger).orElseGet(FJLGameBuild::unknown);
            var diff = GameJarDiff.compare(baseline, gameJar);
            result.detail("baselineBuild", previous.getRaw()).detail("baselineJarSha256", HashUtil.sha256(baseline))
                    .detail("stockJavaDiff", diff);
            result.file("compared", baseline.toString(), diff.addedClasses().size() + " added, "
                    + diff.removedClasses().size() + " removed, " + diff.changedClasses().size() + " changed classes");
        }
        return result;
    }
}
