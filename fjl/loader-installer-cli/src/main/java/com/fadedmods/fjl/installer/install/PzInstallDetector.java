package com.fadedmods.fjl.installer.install;

import java.io.IOException;
import java.nio.file.Files;
import java.nio.file.Path;
import java.util.ArrayList;
import java.util.List;
import java.util.Locale;
import java.util.regex.Pattern;
import java.util.stream.Stream;

/**
 * Inspects a directory and determines whether it is a valid Project Zomboid install,
 * discovering real startup files instead of assuming fixed names only.
 */
public final class PzInstallDetector {

    private static final Pattern NATIVE_LINUX_LAUNCHER = Pattern.compile(
            "(?im)^[^#\\r\\n]*\\bProjectZomboid64\\b");

    public enum Kind {
        CLIENT_WINDOWS,
        CLIENT_MACOS,
        CLIENT_LINUX,
        SERVER_WINDOWS,
        SERVER_LINUX,
        UNKNOWN
    }

    public record Detection(
            boolean valid,
            Kind kind,
            Path root,
            List<Path> startupJsonFiles,
            List<Path> startupBatFiles,
            List<Path> startupShFiles,
            List<Path> startupPlistFiles,
            Path projectZomboidJar,
            String reason
    ) {
    }

    public Detection detect(Path dir) {
        if (dir == null || !Files.isDirectory(dir)) {
            return new Detection(false, Kind.UNKNOWN, dir, List.of(), List.of(), List.of(), List.of(), null,
                    "Path is not a directory");
        }
        Path selected = dir.toAbsolutePath().normalize();
        // The native Linux/Steam Deck Steam folder contains the actual game one level down.
        // Normalize here so explicit paths, automatic discovery, verify and uninstall agree.
        Path nested = selected.resolve("projectzomboid");
        if (!Files.isRegularFile(selected.resolve("projectzomboid.jar"))
                && !Files.isRegularFile(selected.resolve("ProjectZomboid64.json"))
                && Files.isRegularFile(nested.resolve("projectzomboid.jar"))) {
            selected = nested;
        }
        Path macApp = findMacApp(selected);
        Path root = selected.getFileName() != null
                && selected.getFileName().toString().toLowerCase().endsWith(".app")
                ? selected.getParent() : selected;
        if (root == null) {
            root = selected;
        }
        List<Path> jsons = new ArrayList<>();
        List<Path> bats = new ArrayList<>();
        List<Path> shs = new ArrayList<>();
        List<Path> plists = new ArrayList<>();

        // Known primary names first, then scan
        addIfFile(jsons, root.resolve("ProjectZomboid64.json"));
        addIfFile(bats, root.resolve("ProjectZomboid64.bat"));
        addIfFile(bats, root.resolve("ProjectZomboid64ShowConsole.bat"));
        addIfFile(bats, root.resolve("ProjectZomboidServer.bat"));
        addIfFile(bats, root.resolve("StartServer64.bat"));
        addIfFile(shs, root.resolve("start-server.sh"));
        addIfFile(shs, root.resolve("ProjectZomboid64.sh"));
        addIfFile(shs, root.resolve("start-server-bash.sh"));
        if (macApp != null) {
            addIfFile(plists, macApp.resolve("Contents/Info.plist"));
        }

        try (Stream<Path> stream = Files.list(root)) {
            stream.filter(Files::isRegularFile).forEach(p -> {
                String name = p.getFileName().toString().toLowerCase();
                if (name.endsWith(".json") && name.contains("zomboid") && !jsons.contains(p)) {
                    jsons.add(p);
                }
                if (name.endsWith(".bat") && (name.contains("zomboid") || name.contains("server")) && !bats.contains(p)) {
                    bats.add(p);
                }
                if (name.endsWith(".sh") && (name.contains("zomboid") || name.contains("server")) && !shs.contains(p)) {
                    shs.add(p);
                }
            });
        } catch (IOException e) {
            return new Detection(false, Kind.UNKNOWN, root, jsons, bats, shs, plists, null,
                    "Failed listing directory: " + e.getMessage());
        }

        Path jar = root.resolve("projectzomboid.jar");
        if (!Files.isRegularFile(jar)) {
            jar = root.resolve("ProjectZomboid.jar");
        }
        if (!Files.isRegularFile(jar) && Files.isRegularFile(root.resolve("java/projectzomboid.jar"))) {
            // Linux dedicated server layout keeps the game jar under java/.
            jar = root.resolve("java/projectzomboid.jar");
        }
        if (!Files.isRegularFile(jar) && macApp != null) {
            Path[] macJarCandidates = {
                    macApp.resolve("Contents/Java/projectzomboid.jar"),
                    macApp.resolve("Contents/Resources/Java/projectzomboid.jar"),
                    macApp.resolve("Contents/Java/ProjectZomboid.jar")
            };
            for (Path candidate : macJarCandidates) {
                if (Files.isRegularFile(candidate)) {
                    jar = candidate;
                    break;
                }
            }
        }
        boolean hasJar = Files.isRegularFile(jar);
        boolean hasJson = !jsons.isEmpty();
        boolean hasBat = !bats.isEmpty();
        boolean hasSh = !shs.isEmpty();
        boolean hasPlist = !plists.isEmpty();
        boolean hasExe = Files.isRegularFile(root.resolve("ProjectZomboid64.exe"));

        if (!hasJar && !hasJson && !hasBat && !hasSh && !hasPlist && !hasExe) {
            return new Detection(false, Kind.UNKNOWN, root, jsons, bats, shs, plists, null,
                    "Does not look like a Project Zomboid installation "
                            + "(no projectzomboid.jar / startup files / macOS app bundle)");
        }

        Kind kind;
        String os = System.getProperty("os.name", "").toLowerCase();
        boolean serverHint = bats.stream().anyMatch(p -> p.getFileName().toString().toLowerCase().contains("server"))
                || shs.stream().anyMatch(p -> p.getFileName().toString().toLowerCase().contains("server"))
                || Files.isRegularFile(root.resolve("java/zombie/network/GameServer.class"));

        if (hasPlist) {
            kind = Kind.CLIENT_MACOS;
        } else if (hasSh && !os.contains("win")) {
            boolean hasClientShell = shs.stream().anyMatch(p -> !isServerName(p));
            kind = hasClientShell ? Kind.CLIENT_LINUX : Kind.SERVER_LINUX;
        } else if (serverHint && hasBat) {
            kind = Kind.SERVER_WINDOWS;
        } else {
            kind = Kind.CLIENT_WINDOWS;
        }

        return new Detection(true, kind, root, jsons, bats, shs, plists, hasJar ? jar : null, "ok");
    }

    public Detection selectClientWindows(Detection detection) {
        return select(detection, Kind.CLIENT_WINDOWS,
                detection.startupJsonFiles().stream().filter(p -> !isServerName(p)).toList(),
                detection.startupBatFiles().stream().filter(p -> !isServerName(p)).toList(),
                List.of(), List.of());
    }

    public Detection selectClientMacOS(Detection detection) {
        return select(detection, Kind.CLIENT_MACOS,
                List.of(), List.of(), List.of(), detection.startupPlistFiles());
    }

    public Detection selectClientLinux(Detection detection) {
        List<Path> clientJson = detection.startupJsonFiles().stream()
                .filter(PzInstallDetector::isProjectZomboid64Json)
                .toList();
        List<Path> clientShells = detection.startupShFiles().stream()
                .filter(p -> !isServerName(p))
                // Native wrappers consume this JSON; they have no Java invocation to patch.
                // Keep direct-Java custom client scripts alongside the native JSON route.
                .filter(p -> clientJson.isEmpty() || !launchesNativeLinuxBinary(p))
                .toList();
        return select(detection, Kind.CLIENT_LINUX,
                clientJson, List.of(), clientShells, List.of());
    }

    public Detection selectServerWindows(Detection detection) {
        return select(detection, Kind.SERVER_WINDOWS,
                detection.startupJsonFiles().stream().filter(PzInstallDetector::isServerName).toList(),
                detection.startupBatFiles().stream().filter(PzInstallDetector::isServerName).toList(),
                List.of(), List.of());
    }

    public Detection selectServerLinux(Detection detection) {
        List<Path> nativeLauncherJson = detection.startupJsonFiles().stream()
                .filter(PzInstallDetector::isProjectZomboid64Json)
                .toList();
        List<Path> serverShells = detection.startupShFiles().stream()
                .filter(PzInstallDetector::isServerName)
                .toList();

        // Build 42's stock Linux script launches the native ProjectZomboid64 wrapper. That wrapper
        // consumes ProjectZomboid64.json, so there is no Java command in the shell file to patch.
        // Prefer its vmArgs when present; retain direct-Java shell support for custom servers.
        boolean usesNativeLauncher = serverShells.stream().anyMatch(PzInstallDetector::launchesNativeLinuxBinary);
        if (!nativeLauncherJson.isEmpty() && (serverShells.isEmpty() || usesNativeLauncher)) {
            return select(detection, Kind.SERVER_LINUX,
                    nativeLauncherJson, List.of(), List.of(), List.of());
        }
        return select(detection, Kind.SERVER_LINUX,
                List.of(), List.of(), serverShells, List.of());
    }

    public Detection selectServerHosted(Detection detection) {
        return select(detection, Kind.SERVER_LINUX,
                detection.startupJsonFiles().stream().filter(PzInstallDetector::isProjectZomboid64Json).toList(),
                List.of(), List.of(), List.of());
    }

    private static Detection select(
            Detection source, Kind kind,
            List<Path> json, List<Path> bat, List<Path> sh, List<Path> plist) {
        return new Detection(source.valid(), kind, source.root(), json, bat, sh, plist,
                source.projectZomboidJar(), source.reason());
    }

    private static Path findMacApp(Path selected) {
        if (isPzMacApp(selected)) {
            return selected;
        }
        Path[] known = {
                selected.resolve("Project Zomboid.app"),
                selected.resolve("ProjectZomboid.app")
        };
        for (Path candidate : known) {
            if (isPzMacApp(candidate)) {
                return candidate;
            }
        }
        try (Stream<Path> stream = Files.list(selected)) {
            return stream.filter(PzInstallDetector::isPzMacApp).findFirst().orElse(null);
        } catch (IOException e) {
            return null;
        }
    }

    private static boolean isPzMacApp(Path app) {
        return app != null
                && Files.isDirectory(app)
                && app.getFileName() != null
                && app.getFileName().toString().toLowerCase().contains("zomboid")
                && Files.isRegularFile(app.resolve("Contents/Info.plist"))
                && Files.isRegularFile(app.resolve("Contents/MacOS/JavaAppLauncher"));
    }

    private static boolean isServerName(Path path) {
        return path.getFileName().toString().toLowerCase().contains("server");
    }

    private static boolean isProjectZomboid64Json(Path path) {
        return path.getFileName().toString().toLowerCase(Locale.ROOT).equals("projectzomboid64.json");
    }

    private static boolean launchesNativeLinuxBinary(Path script) {
        try {
            return NATIVE_LINUX_LAUNCHER.matcher(Files.readString(script)).find();
        } catch (IOException e) {
            return false;
        }
    }

    private static void addIfFile(List<Path> list, Path p) {
        if (Files.isRegularFile(p)) {
            list.add(p);
        }
    }
}
