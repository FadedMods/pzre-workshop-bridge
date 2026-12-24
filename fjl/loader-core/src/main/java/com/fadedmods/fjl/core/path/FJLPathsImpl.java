package com.fadedmods.fjl.core.path;

import com.fadedmods.fjl.api.FJLPaths;
import com.fadedmods.fjl.api.LoaderConstants;

import java.io.IOException;
import java.nio.file.Files;
import java.nio.file.Path;

public final class FJLPathsImpl implements FJLPaths {

    private final Path gameRoot;
    private final Path zomboidHome;
    private final Path loaderHome;
    private final String diagnosticScope;

    public FJLPathsImpl(Path gameRoot, Path zomboidHome) {
        this(gameRoot, zomboidHome, null);
    }

    public FJLPathsImpl(Path gameRoot, Path zomboidHome, String diagnosticScope) {
        if (diagnosticScope != null && !diagnosticScope.matches("[A-Za-z0-9][A-Za-z0-9._-]{0,95}"))
            throw new IllegalArgumentException("Invalid diagnostic scope");
        this.gameRoot = gameRoot.toAbsolutePath().normalize();
        this.zomboidHome = zomboidHome.toAbsolutePath().normalize();
        this.loaderHome = this.zomboidHome.resolve(LoaderConstants.LOADER_DIR_NAME);
        this.diagnosticScope = diagnosticScope;
    }

    public void ensureDirectories() throws IOException {
        Files.createDirectories(getLogsDir());
        Files.createDirectories(getConfigDir());
        Files.createDirectories(getProfilesDir());
        Files.createDirectories(getDiagnosticsDir());
        Files.createDirectories(getStandalonePluginsDir());
        Files.createDirectories(loaderHome.resolve("data"));
        Files.createDirectories(loaderHome.resolve("backups"));
    }

    @Override
    public Path getGameRoot() {
        return gameRoot;
    }

    @Override
    public Path getZomboidHome() {
        return zomboidHome;
    }

    @Override
    public Path getLoaderHome() {
        return loaderHome;
    }

    @Override
    public Path getLogsDir() {
        Path directory = loaderHome.resolve("logs");
        return diagnosticScope == null ? directory : directory.resolve(diagnosticScope);
    }

    @Override
    public Path getConfigDir() {
        return loaderHome.resolve("config");
    }

    @Override
    public Path getProfilesDir() {
        return loaderHome.resolve("profiles");
    }

    @Override
    public Path getDiagnosticsDir() {
        Path directory = loaderHome.resolve("diagnostics");
        return diagnosticScope == null ? directory : directory.resolve(diagnosticScope);
    }

    @Override
    public Path getStandalonePluginsDir() {
        return gameRoot.resolve(LoaderConstants.LOADER_DIR_NAME).resolve("plugins");
    }

    @Override
    public Path getPluginDataDir(String pluginId) {
        return loaderHome.resolve("data").resolve(pluginId);
    }

    @Override
    public Path getModsDir() {
        return zomboidHome.resolve("mods");
    }
}
