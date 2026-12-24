package com.fadedmods.fjl.core.path;

import org.junit.jupiter.api.Test;
import org.junit.jupiter.api.io.TempDir;
import java.nio.file.Path;
import static org.junit.jupiter.api.Assertions.*;

class CoopDiagnosticPathsTest {
    @TempDir Path root;
    @Test void coopOutputCannotReplaceClientStatusButUsesTheSameInstalledModsAndConfiguration() throws Exception {
        var client = new FJLPathsImpl(root.resolve("game"), root.resolve("home"));
        var coop = new FJLPathsImpl(root.resolve("game"), root.resolve("home"), "coop-server");
        client.ensureDirectories(); coop.ensureDirectories();
        assertEquals(client.getLogsDir().resolve("coop-server"), coop.getLogsDir());
        assertEquals(client.getDiagnosticsDir().resolve("coop-server"), coop.getDiagnosticsDir());
        assertEquals(client.getLoaderHome(), coop.getLoaderHome());
        assertEquals(client.getModsDir(), coop.getModsDir());
        assertEquals(client.getProfilesDir(), coop.getProfilesDir());
        assertEquals(client.getStandalonePluginsDir(), coop.getStandalonePluginsDir());
        assertThrows(IllegalArgumentException.class, () -> new FJLPathsImpl(root, root, "../client"));
    }
}
