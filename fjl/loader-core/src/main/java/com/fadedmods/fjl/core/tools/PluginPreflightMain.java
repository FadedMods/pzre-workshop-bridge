package com.fadedmods.fjl.core.tools;

import com.fadedmods.fjl.api.FJLEnvironment;
import com.fadedmods.fjl.api.FJLGameBuild;
import com.fadedmods.fjl.api.PluginManifest;
import com.fadedmods.fjl.core.log.FJLLoggerImpl;
import com.fadedmods.fjl.core.manifest.PluginManifestParser;
import com.fadedmods.fjl.mixin.FJLMixinBootstrap;
import com.fadedmods.fjl.core.config.LoaderBootstrapConfig;
import com.fadedmods.fjl.transform.StartupPayloadPolicy;

import java.net.URL;
import java.net.URLClassLoader;
import java.nio.file.Files;
import java.nio.file.Path;
import java.util.ArrayList;
import java.util.List;

/** Build-time entrypoint shipped in the agent JAR; never attaches an agent or loads game classes. */
public final class PluginPreflightMain {
    private PluginPreflightMain() {
    }

    public static void main(String[] rawArgs) throws Exception {
        // An explicit root uses the same ownership snapshot as runtime, before loose lookup.
        Path gameRoot = null;
        List<String> positional = new ArrayList<>();
        for (String arg : rawArgs) {
            if (arg.startsWith("--game-root=")) {
                Path root = Path.of(arg.substring("--game-root=".length())).toAbsolutePath().normalize();
                if (!Files.isDirectory(root)) {
                    throw new IllegalArgumentException("Game root does not exist: " + root);
                }
                System.setProperty("fjl.game.root", root.toString());
                gameRoot = root;
                System.out.println("PREFLIGHT_GAME_ROOT " + root);
            } else {
                positional.add(arg);
            }
        }
        String[] args = positional.toArray(String[]::new);
        if (args.length < 3) {
            throw new IllegalArgumentException("Usage: PluginPreflightMain [--game-root=<dir>] <plugin.jar>"
                    + " <PZ-build> <CLIENT|SERVER> [game.jar|classpath-directory ...]");
        }
        var logger = FJLLoggerImpl.bootstrap(false);
        StartupPayloadPolicy payloadPolicy = gameRoot == null ? null : StartupPayloadPolicy.create(
                gameRoot, LoaderBootstrapConfig.resolve(null).isStalePayloadGuard(), logger);
        Path pluginJar = Path.of(args[0]);
        PluginManifest manifest = new PluginManifestParser().parseJar(pluginJar);
        FJLGameBuild build = FJLGameBuild.parse(args[1]);
        FJLEnvironment side = FJLEnvironment.valueOf(args[2].toUpperCase(java.util.Locale.ROOT));
        if (side != FJLEnvironment.CLIENT && side != FJLEnvironment.SERVER) {
            throw new IllegalArgumentException("Side must be CLIENT or SERVER");
        }
        if (!manifest.supportsBuild(build)) {
            throw new IllegalArgumentException("Plugin does not support Project Zomboid " + build);
        }
        if (!manifest.isTransforming()) {
            System.out.println("PREFLIGHT_OK " + manifest.getId() + " (no Mixin configs)");
            return;
        }
        List<URL> classpath = new ArrayList<>();
        for (int index = 3; index < args.length; index++) {
            Path path = Path.of(args[index]);
            if (!Files.exists(path)) {
                throw new IllegalArgumentException("Game classpath entry does not exist: " + path);
            }
            classpath.add(path.toUri().toURL());
        }
        try (URLClassLoader resources = new URLClassLoader(classpath.toArray(URL[]::new),
                ClassLoader.getSystemClassLoader())) {
            FJLMixinBootstrap.Preflight result = FJLMixinBootstrap.preflightPlugin(
                    pluginJar, manifest, side, build, logger, resources, payloadPolicy);
            System.out.println("PREFLIGHT_OK " + manifest.getId() + " configs=" + result.configResources());
            result.skippedConfigs().forEach(reason -> System.out.println("PREFLIGHT_OPTIONAL_SKIPPED " + reason));
            result.notApplicableConfigs().forEach(reason -> System.out.println("PREFLIGHT_VARIANT_NOT_APPLICABLE " + reason));
        }
    }
}
