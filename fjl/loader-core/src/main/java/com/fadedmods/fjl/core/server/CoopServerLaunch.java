package com.fadedmods.fjl.core.server;

import com.fadedmods.fjl.api.FJLLogger;
import com.fadedmods.fjl.api.LoaderConstants;
import com.fadedmods.fjl.api.FJLJvmOptions;
import com.fadedmods.fjl.core.config.LoaderBootstrapConfig;

import java.io.File;
import java.io.IOException;
import java.nio.file.Files;
import java.nio.file.Path;
import java.util.ArrayList;
import java.util.LinkedHashMap;
import java.util.List;
import java.util.Map;
import java.util.jar.JarFile;
import java.util.stream.Collectors;

/** Carries this loader into the separate JVM created by the game's Host/Co-op screen. */
public final class CoopServerLaunch {
    private static volatile Context context;

    private CoopServerLaunch() {}

    public static void configure(LoaderBootstrapConfig config, Path agentJar, FJLLogger logger) {
        context = new Context(config, agentJar.toAbsolutePath().normalize(), logger);
    }

    /** Called only at the verified CoopMaster ProcessBuilder.start call site. */
    public static ProcessBuilder prepare(ProcessBuilder builder) {
        Context current = context;
        if (current == null) throw new IllegalStateException("FJL co-op launch context is unavailable");
        try {
            builder.command(command(builder.command(), current.config, current.agentJar));
            current.logger.info("FJL configured the co-op child JVM; Java selection will use its server Mods list");
            return builder;
        } catch (RuntimeException failure) {
            // The game command contains an administrator password. Never print it.
            current.logger.error("FJL could not configure the co-op child JVM", failure);
            throw failure;
        }
    }

    static List<String> command(List<String> original, LoaderBootstrapConfig config, Path agentJar) {
        int main = original.indexOf("zombie.network.GameServer");
        if (main < 1 || original.subList(main + 1, original.size()).stream().noneMatch("-coop"::equals)) {
            throw new IllegalStateException("FJL co-op command no longer targets the expected GameServer entrypoint");
        }
        String serverName = null;
        for (int i = main + 1; i < original.size(); i++) {
            if (original.get(i).equals("-servername") && i + 1 < original.size()) serverName = original.get(++i);
        }
        if (serverName == null || !serverName.matches("[a-zA-Z0-9_. -]+") || serverName.equals("..")) {
            throw new IllegalStateException("FJL co-op command has no supported server name");
        }
        Path jar = agentJar.toAbsolutePath().normalize();
        requireAgent(jar);
        Map<String, String> properties = new LinkedHashMap<>();
        properties.put("fjl.environment", "SERVER");
        properties.put("fjl.coopServer", "true");
        properties.put(LoaderConstants.PROP_GAME_ROOT, config.getGameRoot().toAbsolutePath().normalize().toString());
        properties.put(LoaderConstants.PROP_ZOMBOID_HOME, config.getZomboidHome().toAbsolutePath().normalize().toString());
        properties.put(LoaderConstants.PROP_SERVER_NAME, serverName);
        properties.put(LoaderConstants.PROP_PROFILE, config.getProfile());
        properties.put(LoaderConstants.PROP_SAFE_MODE, Boolean.toString(config.isSafeMode()));
        properties.put(LoaderConstants.PROP_DEBUG, Boolean.toString(config.isDebug()));
        properties.put(LoaderConstants.PROP_EXPORT_TRANSFORMED, Boolean.toString(config.isExportTransformed()));
        properties.put(LoaderConstants.PROP_PLUGIN_DIRS, paths(config.getExtraPluginDirs()));
        properties.put(LoaderConstants.PROP_WORKSHOP_DIRS, paths(config.getWorkshopDirs()));

        List<String> result = new ArrayList<>();
        String agent = "-javaagent:" + jar;
        for (int i = 0; i < main; i++) {
            String argument = original.get(i);
            if (argument.equals(agent)) continue; // Repeated invocation must not start a second loader.
            if (FJLJvmOptions.isAotOption(argument)) continue;
            boolean replaced = properties.keySet().stream().anyMatch(key -> argument.startsWith("-D" + key + "="));
            if (!replaced) result.add(argument);
        }
        result.add(agent);
        result.add(FJLJvmOptions.AOT_DISABLED);
        properties.forEach((key, value) -> result.add("-D" + key + "=" + value));
        result.addAll(original.subList(main, original.size()));
        return result;
    }

    private static String paths(List<Path> paths) {
        return paths.stream().map(path -> path.toAbsolutePath().normalize().toString()).collect(Collectors.joining(File.pathSeparator));
    }

    private static void requireAgent(Path jar) {
        if (!Files.isRegularFile(jar)) throw new IllegalStateException("FJL co-op agent JAR is missing: " + jar);
        try (JarFile file = new JarFile(jar.toFile())) {
            if (file.getManifest() == null || !"com.fadedmods.fjl.agent.FJLAgent".equals(
                    file.getManifest().getMainAttributes().getValue("Premain-Class"))) {
                throw new IllegalStateException("FJL co-op agent JAR has an unexpected entrypoint: " + jar);
            }
        } catch (IOException failure) {
            throw new IllegalStateException("FJL cannot read its co-op agent JAR: " + jar, failure);
        }
    }

    private record Context(LoaderBootstrapConfig config, Path agentJar, FJLLogger logger) {}
}
