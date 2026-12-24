package com.fadedmods.fjl.core.server;

import com.fadedmods.fjl.api.FJLEnvironment;
import com.fadedmods.fjl.core.config.LoaderBootstrapConfig;
import com.fadedmods.fjl.core.log.FJLLoggerImpl;
import com.fadedmods.fjl.core.path.FJLPathsImpl;
import com.sun.net.httpserver.HttpServer;
import org.junit.jupiter.api.Test;
import org.junit.jupiter.api.io.TempDir;

import java.io.ByteArrayOutputStream;
import java.net.InetSocketAddress;
import java.nio.charset.StandardCharsets;
import java.nio.file.Files;
import java.nio.file.Path;
import java.util.List;
import java.util.zip.ZipEntry;
import java.util.zip.ZipOutputStream;

import static org.junit.jupiter.api.Assertions.assertEquals;
import static org.junit.jupiter.api.Assertions.assertFalse;
import static org.junit.jupiter.api.Assertions.assertTrue;

final class ServerManifestSyncTest {

    @Test
    void staleManifestCannotUndoPrelaunchUpdate(@TempDir Path temp) throws Exception {
        assertEquals("0.4.14", syncVersion(temp, "0.4.14", "0.4.13", false));
    }

    @Test
    void explicitRollbackStillInstallsOlderVersion(@TempDir Path temp) throws Exception {
        assertEquals("0.4.13", syncVersion(temp, "0.4.14", "0.4.13", true));
    }

    @Test
    void installsUpdatesAndKeepsSupportingUnorderedVersionLabels(@TempDir Path temp) throws Exception {
        assertEquals("0.4.14", syncVersion(temp.resolve("upgrade"), "0.4.9", "0.4.14", false));
        assertEquals("winter-stable", syncVersion(temp.resolve("label"), "2026x", "winter-stable", false));
    }

    private static String syncVersion(Path temp, String local, String remote, boolean allowDowngrades) throws Exception {
        var paths = new FJLPathsImpl(temp.resolve("game"), temp.resolve("Zomboid"));
        paths.ensureDirectories();
        var bootstrap = new LoaderBootstrapConfig(paths.getGameRoot(), paths.getZomboidHome(),
                "default", "probe", false, false, false, List.of(), List.of());
        Path installed = paths.getModsDir().resolve("PZOptimized/42/mod.info");
        Files.createDirectories(installed.getParent());
        Files.writeString(installed, "id=PZOptimized\nmodversion=" + local + "\n");

        var zipBytes = new ByteArrayOutputStream();
        try (var zip = new ZipOutputStream(zipBytes)) {
            zip.putNextEntry(new ZipEntry("PZOptimized/42/mod.info"));
            zip.write(("id=PZOptimized\nmodversion=" + remote + "\n").getBytes(StandardCharsets.UTF_8));
            zip.closeEntry();
        }
        var http = HttpServer.create(new InetSocketAddress("127.0.0.1", 0), 0);
        try {
            String url = "http://127.0.0.1:" + http.getAddress().getPort();
            byte[] manifest = """
                    {"mods":[{"id":"PZOptimized","version":"%s","download_url":"%s/mod.zip","zip_name":"mod.zip"}]}
                    """.formatted(remote, url).getBytes(StandardCharsets.UTF_8);
            http.createContext("/manifest", exchange -> {
                exchange.sendResponseHeaders(200, manifest.length);
                try (var response = exchange.getResponseBody()) {
                    response.write(manifest);
                }
            });
            http.createContext("/mod.zip", exchange -> {
                exchange.sendResponseHeaders(200, zipBytes.size());
                try (var response = exchange.getResponseBody()) {
                    zipBytes.writeTo(response);
                }
            });
            http.start();
            Files.writeString(paths.getConfigDir().resolve("server-manifest-sync.json"), """
                    {"enabled":true,"failOnError":true,"modIds":["PZOptimized"],
                     "manifestUrl":"%s/manifest","allowDowngrades":%b}
                    """.formatted(url, allowDowngrades));
            var logger = new FJLLoggerImpl("FJL", paths.getLogsDir().resolve("server-sync.log"), false);
            ServerManifestSync.runIfConfigured(logger, paths, bootstrap, FJLEnvironment.SERVER);
        } finally {
            http.stop(0);
        }
        return Files.readAllLines(installed).get(1).substring("modversion=".length());
    }

    @Test
    void normalizesWindowsZipEntrySeparatorsForLinuxServers() {
        assertEquals(
                "FadedsClearViewUI/42/media/lua/client/Bootstrap.lua",
                ServerManifestSync.normalizeZipEntryName(
                        "FadedsClearViewUI\\42\\media\\lua\\client\\Bootstrap.lua"
                )
        );
        assertEquals(
                "FadedsClearViewUI/42/media/lua/",
                ServerManifestSync.normalizeZipEntryName(
                        "FadedsClearViewUI\\42\\media\\lua\\"
                )
        );
    }

    @Test
    void keepsPersistentBackupsOutsideTheLiveModsDirectory(@TempDir Path temp) {
        Path mods = temp.resolve("Zomboid/mods");

        Path backupRoot = ServerManifestSync.backupRootFor(mods);

        assertEquals(temp.resolve("Zomboid/mod-backups/fjl-server-sync"), backupRoot);
        assertFalse(backupRoot.startsWith(mods));
    }

    @Test
    void relocatesLegacyServerSyncBackupsButLeavesLiveModsAlone(@TempDir Path temp) throws Exception {
        Path mods = temp.resolve("Zomboid/mods");
        Path live = mods.resolve("CommonSenseRebornTest/42/mod.info");
        Path legacy = mods.resolve("CommonSenseRebornTest.fjl-backup-20260828-061635/42/mod.info");
        Files.createDirectories(live.getParent());
        Files.createDirectories(legacy.getParent());
        Files.writeString(live, "version=1.9.57\n");
        Files.writeString(legacy, "version=1.9.56\n");
        Path backupRoot = ServerManifestSync.backupRootFor(mods);

        int moved = ServerManifestSync.relocateLegacyBackups(mods, backupRoot);

        assertEquals(1, moved);
        assertTrue(Files.isRegularFile(live));
        assertFalse(Files.exists(legacy.getParent().getParent()));
        assertTrue(Files.isRegularFile(backupRoot.resolve(
                "CommonSenseRebornTest.fjl-backup-20260828-061635/42/mod.info")));
    }

    @Test
    void swapsPreparedModTransactionallyWithBackupOutsideMods(@TempDir Path temp) throws Exception {
        Path mods = temp.resolve("Zomboid/mods");
        Path target = mods.resolve("CommonSenseRebornTest");
        Path prepared = temp.resolve("work/staging/CommonSenseRebornTest");
        Path backup = ServerManifestSync.backupRootFor(mods)
                .resolve("CommonSenseRebornTest.fjl-backup-20260828-120000");
        Files.createDirectories(target);
        Files.createDirectories(prepared);
        Files.writeString(target.resolve("marker.txt"), "old");
        Files.writeString(prepared.resolve("marker.txt"), "new");

        ServerManifestSync.installPreparedFolder(prepared, target, backup);

        assertEquals("new", Files.readString(target.resolve("marker.txt")));
        assertEquals("old", Files.readString(backup.resolve("marker.txt")));
        assertFalse(backup.startsWith(mods));
    }
}
