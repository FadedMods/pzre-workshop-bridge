package com.fadedmods.fjl.installer;

import com.fadedmods.fjl.installer.cmd.CommandResult;
import com.fadedmods.fjl.installer.cmd.DiagnosticsCommand;
import com.fadedmods.fjl.installer.cmd.InstallClientCommand;
import com.fadedmods.fjl.installer.cmd.InstallPluginCommand;
import com.fadedmods.fjl.installer.cmd.InstallServerCommand;
import com.fadedmods.fjl.installer.cmd.RepairCommand;
import com.fadedmods.fjl.installer.cmd.StatusCommand;
import com.fadedmods.fjl.installer.cmd.UninstallCommand;
import com.fadedmods.fjl.installer.cmd.VerifyCommand;
import com.google.gson.Gson;

import java.util.ArrayList;
import java.util.LinkedHashMap;
import java.util.List;
import java.util.Map;
import java.util.stream.Stream;

/**
 * CLI entry for Faded Mod Installer and manual installs.
 * Every command supports --json with deterministic exit codes.
 */
public final class FJLInstallerMain {

    public static final int EXIT_OK = 0;
    public static final int EXIT_USAGE = 2;
    public static final int EXIT_NOT_INSTALLED = 3;
    public static final int EXIT_INVALID_TARGET = 4;
    public static final int EXIT_FAILED = 5;
    public static final int EXIT_NEEDS_REPAIR = 6;

    // JSON mode is a subprocess protocol. Keep each response on one physical line so a
    // parent process can recover the final record even if a shell or host writes a notice.
    private static final Gson GSON = new Gson();

    public static void main(String[] args) {
        int code = run(args);
        System.exit(code);
    }

    public static int run(String[] args) {
        if (args.length == 0) {
            printUsage();
            return EXIT_USAGE;
        }
        boolean json = false;
        List<String> filtered = new ArrayList<>();
        for (String a : args) {
            if ("--json".equals(a)) {
                json = true;
            } else {
                filtered.add(a);
            }
        }
        if (filtered.isEmpty()) {
            if (json) {
                CommandResult result = CommandResult.fail(EXIT_USAGE, "", "Missing command");
                System.out.println(GSON.toJson(result.toJsonMap()));
            } else {
                printUsage();
            }
            return EXIT_USAGE;
        }
        String command = filtered.get(0);
        Map<String, String> opts = parseOpts(filtered.subList(1, filtered.size()));
        CommandResult result;
        try {
            result = switch (command) {
                case "status" -> new StatusCommand().execute(opts);
                case "install-client" -> new InstallClientCommand().execute(opts);
                case "install-client-macos" -> new InstallClientCommand().executeMacOS(opts);
                case "install-client-linux" -> new InstallClientCommand().executeLinux(opts);
                case "install-server-windows" -> new InstallServerCommand(InstallServerCommand.Platform.WINDOWS).execute(opts);
                case "install-server-linux" -> new InstallServerCommand(InstallServerCommand.Platform.LINUX).execute(opts);
                case "install-server-hosted" -> InstallServerCommand.hostedLinux().execute(opts);
                case "install-plugin" -> new InstallPluginCommand().execute(opts);
                case "verify" -> new VerifyCommand().execute(opts);
                case "repair" -> new RepairCommand().execute(opts);
                case "uninstall" -> new UninstallCommand().execute(opts);
                case "print-diagnostics" -> new DiagnosticsCommand().execute(opts);
                case "doctor" -> new com.fadedmods.fjl.installer.cmd.DoctorCommand().execute(opts);
                case "preflight" -> new com.fadedmods.fjl.installer.cmd.PreflightCommand().execute(opts);
                case "audit-build" -> new com.fadedmods.fjl.installer.cmd.GameBuildAuditCommand().execute(opts);
                case "help", "--help", "-h" -> {
                    if (!json) {
                        printUsage();
                    }
                    yield CommandResult.ok("help", "Usage available").detail("usage", usage());
                }
                default -> CommandResult.fail(EXIT_USAGE, command, "Unknown command: " + command);
            };
        } catch (Exception e) {
            result = CommandResult.fail(EXIT_FAILED, command, e.getMessage() == null ? e.toString() : e.getMessage());
            result.getDetails().put("exception", e.toString());
            result.getDetails().put("causes", Stream.iterate(e, java.util.Objects::nonNull, Throwable::getCause)
                    .map(Throwable::toString).toList());
            System.err.println("[ERROR] FJL installer command failed: " + command);
            e.printStackTrace(System.err);
        }

        if (json) {
            System.out.println(GSON.toJson(result.toJsonMap()));
        } else {
            System.out.println("[" + result.getCode() + "] " + result.getCommand() + ": " + result.getMessage());
            if (!result.getFiles().isEmpty()) {
                result.getFiles().forEach(f ->
                        System.out.println("  " + f.action() + " " + f.path() + (f.note() != null ? " (" + f.note() + ")" : "")));
            }
        }
        return result.getCode();
    }

    private static Map<String, String> parseOpts(List<String> args) {
        Map<String, String> map = new LinkedHashMap<>();
        for (int i = 0; i < args.size(); i++) {
            String a = args.get(i);
            if (a.startsWith("--")) {
                String key = a.substring(2);
                if (i + 1 < args.size() && !args.get(i + 1).startsWith("--")) {
                    map.put(key, args.get(++i));
                } else {
                    map.put(key, "true");
                }
            }
        }
        return map;
    }

    private static void printUsage() {
        System.out.println(usage());
    }

    private static String usage() {
        return """
                Faded's Java Loader installer CLI (fjl)
                Usage: fjl <command> [options] [--json]

                Commands:
                  status
                  install-client [--game-dir <path>] [--agent-jar <path>]
                  install-client-macos [--game-dir <path>] [--agent-jar <path>]
                  install-client-linux [--game-dir <path>] [--agent-jar <path>]
                  install-server-windows --server-dir <path> [--agent-jar <path>]
                  install-server-linux --server-dir <path> [--agent-jar <path>]
                  install-server-hosted --server-dir <path> [--agent-jar <path>]
                  install-plugin --package <path> [--game-dir <path>] [--sha256 <hex>]
                    [--signature <path> --trusted-key <path>]
                    [--signature-policy ALLOW_UNSIGNED|WARN_UNSIGNED|REQUIRE_TRUSTED_SIGNATURE]
                  verify [--game-dir <path> | --server-dir <path>]
                  repair [--game-dir <path> | --server-dir <path>]
                  uninstall [--game-dir <path> | --server-dir <path>]
                  print-diagnostics [--zomboid-home <path>]
                  doctor [--game-dir <path> | --server-dir <path>] [--zomboid-home <path>] [--support-out <new.json>]
                  preflight --plugins <JAR/mod-directory;...> --game-dir <path> [--build <version>] --side CLIENT|SERVER [--strict-linkage]
                  audit-build --game-dir <path> [--baseline-jar <path>] [--side CLIENT|SERVER]

                Install/repair options:
                  --zomboid-home <path>   Existing bridge's client/server cache directory
                  --bridge-dir <path>     Override bridge source from the extracted release

                Exit codes: 0=ok 2=usage 3=not installed 4=invalid target 5=failed 6=needs repair
                """;
    }
}
