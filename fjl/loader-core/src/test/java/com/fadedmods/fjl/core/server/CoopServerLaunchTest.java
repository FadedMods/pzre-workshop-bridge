package com.fadedmods.fjl.core.server;

import com.fadedmods.fjl.api.LoaderConstants;
import com.fadedmods.fjl.core.config.LoaderBootstrapConfig;
import com.fadedmods.fjl.core.log.FJLLoggerImpl;
import org.junit.jupiter.api.Test;
import org.junit.jupiter.api.io.TempDir;

import java.nio.file.Files;
import java.nio.file.Path;
import java.util.ArrayList;
import java.util.List;
import java.util.jar.Attributes;
import java.util.jar.JarOutputStream;
import java.util.jar.Manifest;

import static org.junit.jupiter.api.Assertions.*;

class CoopServerLaunchTest {
    @TempDir Path temp;

    @Test void removesParentAotCacheBeforeChildJvmStartsAndKeepsGcAndGameArguments() throws Exception {
        Path jar = agent();
        var original = List.of("java", "-Xmx6g", "-XX:+UseG1GC", "-XX:AOTCache=pzopt/aot/pzopt.aot",
                "-XX:AOTMode=on", "zombie.network.GameServer", "-coop", "-servername", "Friends Server");
        var prepared = CoopServerLaunch.command(original, config(), jar);
        assertTrue(prepared.containsAll(List.of("-Xmx6g", "-XX:+UseG1GC", "-XX:AOTMode=off")));
        assertFalse(prepared.contains("-XX:AOTMode=on"));
        assertTrue(prepared.stream().noneMatch(s -> s.startsWith("-XX:AOTCache=")));
        assertEquals(prepared, CoopServerLaunch.command(prepared, config(), jar));
        assertEquals(original.subList(5, original.size()), prepared.subList(prepared.indexOf("zombie.network.GameServer"), prepared.size()));
    }

    @Test
    void inheritsOnlyLoaderContextBeforeMainAndKeepsGameArgumentsAsIndividualTokens() throws Exception {
        Path agent = agent();
        LoaderBootstrapConfig config = config();
        List<String> gameArgs = List.of("zombie.network.GameServer", "-coop", "-servername", "Friends Server",
                "-adminusername", "admin", "-adminpassword", "private password", "-cachedir=" + temp);
        List<String> original = new ArrayList<>(List.of("java.exe", "-Xmx4g", "-cp", "path with spaces/classes",
                "-Dfjl.environment=CLIENT", "-Dfjl.serverName=wrong"));
        original.addAll(gameArgs);
        List<String> command = CoopServerLaunch.command(original, config, agent);
        int main = command.indexOf("zombie.network.GameServer");
        assertEquals(gameArgs, command.subList(main, command.size()));
        assertEquals(List.of("java.exe", "-Xmx4g", "-cp", "path with spaces/classes"), command.subList(0, 4));
        assertTrue(command.indexOf("-javaagent:" + agent) < main);
        assertTrue(command.contains("-Dfjl.environment=SERVER"));
        assertTrue(command.contains("-Dfjl.coopServer=true"));
        assertTrue(command.contains("-Dfjl.serverName=Friends Server"));
        assertTrue(command.contains("-Dfjl.gameRoot=" + config.getGameRoot()));
        assertTrue(command.contains("-Dfjl.zomboidHome=" + config.getZomboidHome()));
        assertTrue(command.contains("-Dfjl.safeMode=true"));
        assertTrue(command.contains("-Dfjl.debug=true"));
        assertTrue(command.contains("-Dfjl.exportTransformed=true"));
        assertTrue(command.contains("-Dfjl.profile=my-profile"));
        assertTrue(command.contains("-Dfjl.pluginDirs=" + config.getExtraPluginDirs().getFirst()));
        assertTrue(command.contains("-Dfjl.workshopDirs=" + config.getWorkshopDirs().getFirst()));
        assertFalse(command.contains("-Dfjl.environment=CLIENT"));
        assertFalse(command.contains("-Dfjl.serverName=wrong"));
        assertEquals(1, command.stream().filter(value -> value.startsWith("-javaagent:")).count());
        assertEquals(command, CoopServerLaunch.command(command, config, agent));
        assertFalse(original.stream().anyMatch(value -> value.startsWith("-javaagent:")));
    }

    @Test
    void unsupportedLaunchAndMissingAgentFailBeforeMutatingBuilder() throws Exception {
        assertThrows(IllegalStateException.class, () -> CoopServerLaunch.command(
                List.of("java", "unrelated.Main"), config(), agent()));
        assertThrows(IllegalStateException.class, () -> CoopServerLaunch.command(
                List.of("java", "zombie.network.GameServer", "-coop"), config(), agent()));
        List<String> original = List.of("java", "zombie.network.GameServer", "-coop", "-servername", "test");
        ProcessBuilder builder = new ProcessBuilder(original);
        CoopServerLaunch.configure(config(), temp.resolve("missing.jar"), FJLLoggerImpl.bootstrap(false));
        assertThrows(IllegalStateException.class, () -> CoopServerLaunch.prepare(builder));
        assertEquals(original, builder.command());
        Path wrong = temp.resolve("wrong.jar");
        Manifest manifest = new Manifest();
        manifest.getMainAttributes().put(Attributes.Name.MANIFEST_VERSION, "1.0");
        manifest.getMainAttributes().putValue("Premain-Class", "another.Agent");
        try (var ignored = new JarOutputStream(Files.newOutputStream(wrong), manifest)) {}
        assertThrows(IllegalStateException.class, () -> CoopServerLaunch.command(original, config(), wrong));
    }

    @Test
    void serverBootstrapReadsItsOwnIniNotClientsDefaultsOrOneShotRequest() throws Exception {
        Path home = config().getZomboidHome();
        Files.createDirectories(home.resolve("mods"));
        Files.createDirectories(home.resolve("Server"));
        Files.writeString(home.resolve("mods/default.txt"), "mods { mod = ClientOnly, }\n");
        Files.writeString(home.resolve("Server/Friends Server.ini"), "Mods=ServerOnly;SharedMod\n");
        com.fadedmods.fjl.core.enabled.ModSelectionRequest.write(home, config().getProfile(),
                java.util.Set.of("ClientOnly"), "server");
        List<String> command = CoopServerLaunch.command(List.of("java", "zombie.network.GameServer", "-coop",
                "-servername", "Friends Server"), config(), agent());
        String selected = command.stream().filter(value -> value.startsWith("-D" + LoaderConstants.PROP_SERVER_NAME + "="))
                .findFirst().orElseThrow().split("=", 2)[1];
        var resolver = new com.fadedmods.fjl.core.enabled.EnabledModResolver(FJLLoggerImpl.bootstrap(false),
                home.resolve("FadedJavaLoader/profiles"), home, config().getProfile(), selected,
                com.fadedmods.fjl.api.FJLEnvironment.SERVER);
        assertEquals(java.util.Set.of("serveronly", "sharedmod"), resolver.readPzEnabledMods());
        resolver.resolve(List.of());
        assertNull(resolver.getStartupRequest());
        assertTrue(Files.isRegularFile(home.resolve("FadedJavaLoader/next-session.json")));
    }

    private LoaderBootstrapConfig config() {
        return new LoaderBootstrapConfig(temp.resolve("game root"), temp.resolve("Zomboid"), "my-profile", "parent",
                true, true, true, List.of(temp.resolve("extra plugins")), List.of(temp.resolve("workshop")));
    }

    private Path agent() throws Exception {
        Path agent = temp.resolve("FJL agent with spaces.jar");
        Manifest manifest = new Manifest();
        manifest.getMainAttributes().put(Attributes.Name.MANIFEST_VERSION, "1.0");
        manifest.getMainAttributes().putValue("Premain-Class", "com.fadedmods.fjl.agent.FJLAgent");
        try (var ignored = new JarOutputStream(Files.newOutputStream(agent), manifest)) {}
        return agent;
    }
}
