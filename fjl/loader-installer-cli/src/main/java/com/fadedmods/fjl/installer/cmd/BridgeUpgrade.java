package com.fadedmods.fjl.installer.cmd;

import com.fadedmods.fjl.api.LoaderConstants;
import com.fadedmods.fjl.core.util.HashUtil;
import com.fadedmods.fjl.installer.install.InstallerFileOps;

import java.io.IOException;
import java.nio.charset.StandardCharsets;
import java.nio.file.Files;
import java.nio.file.LinkOption;
import java.nio.file.Path;
import java.util.ArrayList;
import java.util.List;
import java.util.Map;
import java.util.UUID;

/** Refresh an already installed bridge alongside the agent when an older desktop installer calls us. */
final class BridgeUpgrade {
    private static final String BRIDGE = "FadedJavaLoaderBridge";

    private BridgeUpgrade() { }

    static void updateExisting(Map<String, String> opts, CommandResult result) throws IOException {
        Path source = opts.containsKey("bridge-dir") ? Path.of(opts.get("bridge-dir"))
                : InstallClientCommand.besideRunningInstaller(BRIDGE);
        if (!Files.isDirectory(source)) {
            result.detail("bridgeUpgrade", "No packaged bridge found; install the bridge from the release ZIP");
            return;
        }
        source = source.toAbsolutePath().normalize();
        Path home = DiagnosticsCommand.resolveZomboidHome(opts);
        Path target = home.resolve("mods").resolve(BRIDGE);
        if (!Files.isDirectory(target, LinkOption.NOFOLLOW_LINKS)) {
            result.detail("bridgeUpgrade", "No existing bridge at " + target
                    + "; deploy the packaged bridge with the mod installer");
            return;
        }
        for (Path directory : List.of(home, home.resolve("mods"), target)) {
            if (Files.isSymbolicLink(directory)) {
                throw new IOException("Refusing bridge upgrade through symbolic link " + directory);
            }
        }
        List<String> sourceInfo = bridgeInfo(source);
        if (!sourceInfo.contains("id=" + BRIDGE) || !bridgeInfo(target).contains("id=" + BRIDGE)) {
            throw new IOException("Cannot verify FadedJavaLoaderBridge identity in " + source + " and " + target);
        }
        List<Path> changed = new ArrayList<>();
        try (var tree = Files.walk(source)) {
            for (Path entry : tree.toList()) {
                if (Files.isSymbolicLink(entry)) {
                    throw new IOException("Packaged bridge contains a symbolic link: " + entry);
                }
                Path relative = source.relativize(entry);
                Path destination = target.resolve(relative);
                for (Path cursor = destination; cursor != null && cursor.startsWith(target); cursor = cursor.getParent()) {
                    if (Files.isSymbolicLink(cursor)) {
                        throw new IOException("Installed bridge contains a symbolic link: " + cursor);
                    }
                }
                if (Files.isRegularFile(entry) && (!Files.isRegularFile(destination)
                        || Files.mismatch(entry, destination) != -1)) {
                    changed.add(relative);
                }
            }
        }
        // A verified replacement can retire earlier official JARs that claim the same plugin ID.
        List<Path> retired = new ArrayList<>();
        Map<String, String> official = Map.of(
                "1.0.1", "d57b2eff240b7a8e174f70223e86fa1c3693ce703aa4c37c7291492013715c38",
                "1.0.2", "6ab5752de6426dcfb243078c1506eacdc7d83de7b27f70d9833eba56d564a9de",
                "1.0.3", "8d796964b5b442f3735fe3f4faf61d289455a6f9ce801191a7e67f4b70504266",
                "1.0.4", "90dac2eb5743c9d309f3e3ac2c2387a0da08fcafd844283554b29debb718821f",
                "1.0.5", "649fb6ccf6ea62b2de815895a0e397fac2b6f0337c665ea8803d186802f920bc");
        boolean replacement = false;
        for (String version : List.of("1.0.5", "1.0.4", "1.0.3", "1.0.2", "1.0.1")) {
            Path jar = Path.of("42/java/FadedStack-Coop-" + version + ".jar");
            Path packaged = source.resolve(jar);
            Path installed = target.resolve(jar);
            if (Files.isRegularFile(packaged, LinkOption.NOFOLLOW_LINKS)
                    && HashUtil.sha256(packaged).equals(official.get(version))) {
                replacement = true;
            } else if (replacement && !Files.exists(packaged)
                    && Files.isRegularFile(installed, LinkOption.NOFOLLOW_LINKS)
                    && HashUtil.sha256(installed).equals(official.get(version))) {
                retired.add(jar);
            }
        }
        if (changed.isEmpty() && retired.isEmpty()) {
            result.detail("bridgeUpgrade", "Existing bridge matches packaged files");
            return;
        }
        Path backup = home.resolve(LoaderConstants.LOADER_DIR_NAME).resolve("backups")
                .resolve("bridge-" + UUID.randomUUID());
        List<Path> existed = new ArrayList<>();
        // Finish all backups before changing any file. Keep custom files absent from the package.
        for (Path relative : changed) {
            Path destination = target.resolve(relative);
            if (Files.exists(destination)) {
                if (!Files.isRegularFile(destination)) {
                    throw new IOException("Cannot replace non-file in bridge: " + destination);
                }
                InstallerFileOps.copyAtomically(destination, backup.resolve(relative));
                existed.add(relative);
            }
        }
        for (Path relative : retired) {
            InstallerFileOps.copyAtomically(target.resolve(relative), backup.resolve(relative));
        }
        Files.createDirectories(backup);
        Files.writeString(backup.resolve("upgrade.txt"), "source=" + source + "\ntarget=" + target
                + "\nversion=" + LoaderConstants.VERSION + "\n", StandardCharsets.UTF_8);
        List<Path> written = new ArrayList<>();
        List<Path> removed = new ArrayList<>();
        try {
            for (Path relative : changed) {
                InstallerFileOps.copyAtomically(source.resolve(relative), target.resolve(relative));
                written.add(relative);
            }
            for (Path relative : retired) {
                Files.delete(target.resolve(relative));
                removed.add(relative);
            }
        } catch (IOException failure) {
            for (Path relative : removed.reversed()) {
                try {
                    InstallerFileOps.copyAtomically(backup.resolve(relative), target.resolve(relative));
                } catch (IOException rollbackFailure) {
                    failure.addSuppressed(rollbackFailure);
                }
            }
            for (Path relative : written.reversed()) {
                try {
                    if (existed.contains(relative)) {
                        InstallerFileOps.copyAtomically(backup.resolve(relative), target.resolve(relative));
                    } else {
                        Files.deleteIfExists(target.resolve(relative));
                    }
                } catch (IOException rollbackFailure) {
                    failure.addSuppressed(rollbackFailure);
                }
            }
            throw failure;
        }
        result.file("modified", target.toString(), "updated " + changed.size() + " packaged bridge files and retired "
                + retired.size() + " superseded official plugin files");
        result.file("backup", backup.toString(), "bridge files before upgrade");
        String version = sourceInfo.stream().filter(line -> line.startsWith("modversion="))
                .map(line -> line.substring("modversion=".length())).findFirst().orElse("");
        result.detail("bridgeUpgrade", version.isBlank() ? "Updated existing bridge" : "Updated existing bridge to " + version);
    }

    private static List<String> bridgeInfo(Path directory) throws IOException {
        Path info = directory.resolve("42/mod.info");
        if (!Files.isRegularFile(info, LinkOption.NOFOLLOW_LINKS)) {
            info = directory.resolve("mod.info");
        }
        if (!Files.isRegularFile(info, LinkOption.NOFOLLOW_LINKS)) {
            return List.of();
        }
        return Files.readAllLines(info, StandardCharsets.UTF_8).stream().map(String::trim).toList();
    }
}
