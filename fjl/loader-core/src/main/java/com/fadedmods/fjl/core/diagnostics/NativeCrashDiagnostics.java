package com.fadedmods.fjl.core.diagnostics;

import java.lang.management.ManagementFactory;
import java.nio.file.InvalidPathException;
import java.nio.file.Path;
import java.util.LinkedHashSet;
import java.util.List;
import java.util.Locale;

/** Correlates the FJL run with HotSpot's fatal-error report without changing JVM signal handling. */
public record NativeCrashDiagnostics(long pid, List<String> errorFileCandidates, Boolean linuxSignalChainingPreload) {
    public static NativeCrashDiagnostics capture() {
        long pid = ProcessHandle.current().pid();
        String option = "-XX:ErrorFile=";
        Path workDir = Path.of(System.getProperty("user.dir")).toAbsolutePath().normalize();
        var reports = new LinkedHashSet<String>();
        ManagementFactory.getRuntimeMXBean().getInputArguments().stream()
                .filter(argument -> argument.startsWith(option))
                .reduce((first, last) -> last)
                .ifPresent(argument -> {
                    String path = argument.substring(option.length()).replace("%p", Long.toString(pid));
                    if (!path.isBlank()) {
                        try {
                            reports.add(workDir.resolve(path).normalize().toString());
                        } catch (InvalidPathException ignored) {
                            // JVM fallback locations remain available when the configured path is unusable.
                        }
                    }
                });
        String defaultName = "hs_err_pid" + pid + ".log";
        reports.add(workDir.resolve(defaultName).toString());
        try {
            reports.add(Path.of(System.getProperty("java.io.tmpdir", "."), defaultName).toAbsolutePath().normalize().toString());
        } catch (InvalidPathException ignored) {
            // The working directory is still a candidate.
        }
        Boolean signalChaining = null;
        if (System.getProperty("os.name", "").toLowerCase(Locale.ROOT).contains("linux")) {
            String preload = System.getenv("LD_PRELOAD");
            signalChaining = preload != null && java.util.Arrays.stream(preload.split("[:\\s]+"))
                    .anyMatch(entry -> entry.equals("libjsig.so") || entry.endsWith("/libjsig.so"));
        }
        return new NativeCrashDiagnostics(pid, List.copyOf(reports), signalChaining);
    }
}
