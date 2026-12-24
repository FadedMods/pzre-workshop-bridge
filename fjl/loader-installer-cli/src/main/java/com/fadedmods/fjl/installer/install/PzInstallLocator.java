package com.fadedmods.fjl.installer.install;

import java.io.IOException;
import java.nio.charset.StandardCharsets;
import java.nio.file.Files;
import java.nio.file.Path;
import java.util.ArrayList;
import java.util.LinkedHashSet;
import java.util.List;
import java.util.Optional;
import java.util.Set;
import java.util.regex.Matcher;
import java.util.regex.Pattern;

/** Locates a local Steam Project Zomboid installation without machine-specific defaults. */
public final class PzInstallLocator {

    private static final Pattern VDF_PATH = Pattern.compile("\"path\"\\s+\"([^\"]+)\"");
    private static final Pattern INSTALL_DIR = Pattern.compile("\"installdir\"\\s+\"([^\"]+)\"");

    public Optional<Path> locate() {
        Set<Path> steamRoots = new LinkedHashSet<>();
        addWindowsRoots(steamRoots);
        addUnixRoots(steamRoots);

        List<Path> libraries = new ArrayList<>(steamRoots);
        for (Path root : List.copyOf(steamRoots)) {
            Path vdf = root.resolve("steamapps").resolve("libraryfolders.vdf");
            if (!Files.isRegularFile(vdf)) {
                continue;
            }
            try {
                Matcher matcher = VDF_PATH.matcher(Files.readString(vdf, StandardCharsets.UTF_8));
                while (matcher.find()) {
                    String decoded = matcher.group(1).replace("\\\\", "\\");
                    libraries.add(Path.of(decoded));
                }
            } catch (IOException | RuntimeException e) {
                reportReadFailure(vdf, e);
            }
        }

        PzInstallDetector detector = new PzInstallDetector();
        for (Path library : new LinkedHashSet<>(libraries)) {
            Path steamapps = library.resolve("steamapps");
            Path manifest = steamapps.resolve("appmanifest_108600.acf");
            if (Files.isRegularFile(manifest)) {
                try {
                    Matcher matcher = INSTALL_DIR.matcher(Files.readString(manifest, StandardCharsets.UTF_8));
                    if (matcher.find()) {
                        Path candidate = steamapps.resolve("common").resolve(matcher.group(1));
                        if (detector.detect(candidate).valid()) {
                            return Optional.of(candidate.toAbsolutePath().normalize());
                        }
                    }
                } catch (IOException | RuntimeException e) {
                    reportReadFailure(manifest, e);
                }
            }
            for (String folder : List.of("ProjectZomboid", "Project Zomboid")) {
                Path candidate = steamapps.resolve("common").resolve(folder);
                if (detector.detect(candidate).valid()) {
                    return Optional.of(candidate.toAbsolutePath().normalize());
                }
            }
        }
        return Optional.empty();
    }

    private static void addWindowsRoots(Set<Path> roots) {
        addEnvironmentRoot(roots, "ProgramFiles(x86)");
        addEnvironmentRoot(roots, "ProgramFiles");
    }

    private static void addEnvironmentRoot(Set<Path> roots, String variable) {
        String value = System.getenv(variable);
        if (value != null && !value.isBlank()) {
            roots.add(Path.of(value).resolve("Steam"));
        }
    }

    private static void addUnixRoots(Set<Path> roots) {
        String home = System.getProperty("user.home");
        if (home == null || home.isBlank()) {
            return;
        }
        Path userHome = Path.of(home);
        roots.add(userHome.resolve(".steam").resolve("steam"));
        roots.add(userHome.resolve(".local").resolve("share").resolve("Steam"));
        roots.add(userHome.resolve(".var/app/com.valvesoftware.Steam/data/Steam"));
        roots.add(userHome.resolve("snap/steam/common/.local/share/Steam"));
        roots.add(userHome.resolve("Library").resolve("Application Support").resolve("Steam"));
    }

    private static void reportReadFailure(Path file, Exception cause) {
        System.err.println("[WARN] Failed reading Steam metadata " + file);
        cause.printStackTrace(System.err);
    }
}
