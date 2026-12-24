package com.fadedmods.fjl.installer.cmd;

import com.fadedmods.fjl.api.LoaderConstants;
import com.fadedmods.fjl.installer.FJLInstallerMain;
import com.google.gson.JsonParseException;
import com.google.gson.JsonParser;

import java.nio.charset.StandardCharsets;
import java.nio.file.Files;
import java.nio.file.Path;
import java.util.ArrayList;
import java.util.List;
import java.util.Map;

public final class DiagnosticsCommand {

    public CommandResult execute(Map<String, String> opts) throws Exception {
        Path zomboidHome = resolveZomboidHome(opts);
        Path diag = zomboidHome.resolve(LoaderConstants.LOADER_DIR_NAME).resolve("diagnostics").resolve("fjl-diagnostics.json");
        Path log = zomboidHome.resolve(LoaderConstants.LOADER_DIR_NAME).resolve("logs").resolve("fjl-latest.log");
        CommandResult r = CommandResult.ok("print-diagnostics", "Diagnostics paths resolved");
        r.detail("diagnosticsPath", diag.toString());
        r.detail("logPath", log.toString());
        r.detail("diagnosticsExists", Files.isRegularFile(diag));
        r.detail("logExists", Files.isRegularFile(log));
        if (Files.isRegularFile(diag)) {
            String diagnostics = Files.readString(diag, StandardCharsets.UTF_8);
            r.detail("diagnostics", diagnostics);
            r.detail("nativeCrashReports", nativeCrashReports(diagnostics));
            r.file("read", diag.toString(), null);
        } else {
            return CommandResult.fail(FJLInstallerMain.EXIT_NOT_INSTALLED, "print-diagnostics",
                    "No diagnostics file at " + diag);
        }
        return r;
    }

    private static List<String> nativeCrashReports(String diagnostics) {
        List<String> reports = new ArrayList<>();
        try {
            var crash = JsonParser.parseString(diagnostics).getAsJsonObject().getAsJsonObject("nativeCrash");
            if (crash != null && crash.has("errorFileCandidates")) {
                for (var candidate : crash.getAsJsonArray("errorFileCandidates")) {
                    Path path = Path.of(candidate.getAsString());
                    if (path.isAbsolute() && Files.isRegularFile(path)) {
                        reports.add(path.toString());
                    }
                }
            }
        } catch (JsonParseException | IllegalStateException | IllegalArgumentException ignored) {
            // A partial or older diagnostics file remains available as text.
        }
        return List.copyOf(reports);
    }

    static Path resolveZomboidHome(Map<String, String> opts) {
        if (opts.containsKey("zomboid-home")) {
            return Path.of(opts.get("zomboid-home")).toAbsolutePath().normalize();
        }
        String configured = System.getProperty(LoaderConstants.PROP_ZOMBOID_HOME);
        if (configured == null || configured.isBlank()) {
            configured = System.getenv(LoaderConstants.ENV_ZOMBOID_HOME);
        }
        if (configured != null && !configured.isBlank()) {
            return Path.of(configured).toAbsolutePath().normalize();
        }
        return Path.of(System.getProperty("user.home"), "Zomboid").toAbsolutePath().normalize();
    }
}
