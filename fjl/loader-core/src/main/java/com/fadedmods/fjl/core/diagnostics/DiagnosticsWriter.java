package com.fadedmods.fjl.core.diagnostics;

import com.fadedmods.fjl.api.FJLEnvironment;
import com.fadedmods.fjl.api.FJLGameBuild;
import com.fadedmods.fjl.api.FJLVersion;
import com.fadedmods.fjl.api.LoaderConstants;
import com.fadedmods.fjl.core.plugin.PluginContainerImpl;
import com.fadedmods.fjl.core.bridge.LuaBridgeBootstrap;
import com.fadedmods.fjl.core.bridge.LuaBridgeFacade;
import com.fadedmods.fjl.core.compat.GameHookPreflight;
import com.fadedmods.fjl.mixin.FJLMixinBootstrap;
import com.google.gson.Gson;
import com.google.gson.GsonBuilder;
import com.google.gson.JsonArray;
import com.google.gson.JsonObject;

import java.io.IOException;
import java.nio.charset.StandardCharsets;
import java.nio.file.Files;
import java.nio.file.Path;
import java.util.Collection;
import java.util.List;
import java.util.Map;

public final class DiagnosticsWriter {

    private static final Gson GSON = new GsonBuilder().setPrettyPrinting().create();

    public void write(
            Path diagnosticsDir,
            FJLVersion loaderVersion,
            FJLGameBuild gameBuild,
            FJLEnvironment environment,
            Path gameRoot,
            Path zomboidHome,
            boolean safeMode,
            boolean agentActive,
            Collection<PluginContainerImpl> plugins,
            List<String> transformationResults,
            String failureCause
    ) throws IOException {
        write(diagnosticsDir, loaderVersion, gameBuild, environment, gameRoot, zomboidHome,
                safeMode, agentActive, plugins, transformationResults, failureCause, Map.of());
    }

    public void write(
            Path diagnosticsDir, FJLVersion loaderVersion, FJLGameBuild gameBuild,
            FJLEnvironment environment, Path gameRoot, Path zomboidHome, boolean safeMode,
            boolean agentActive, Collection<PluginContainerImpl> plugins,
            List<String> transformationResults, String failureCause,
            Map<String, Object> startupPayloadGuard
    ) throws IOException {
        write(diagnosticsDir, loaderVersion, gameBuild, environment, gameRoot, zomboidHome,
                safeMode, agentActive, plugins, transformationResults, failureCause,
                startupPayloadGuard, List.of(), null);
    }

    public void write(
            Path diagnosticsDir, FJLVersion loaderVersion, FJLGameBuild gameBuild,
            FJLEnvironment environment, Path gameRoot, Path zomboidHome, boolean safeMode,
            boolean agentActive, Collection<PluginContainerImpl> plugins,
            List<String> transformationResults, String failureCause,
            Map<String, Object> startupPayloadGuard, List<GameHookPreflight.Check> gameHooks,
            String compatibilityFallback
    ) throws IOException {
        Files.createDirectories(diagnosticsDir);
        JsonObject root = new JsonObject();
        root.addProperty("product", LoaderConstants.PRODUCT_NAME);
        root.addProperty("loaderVersion", loaderVersion.getRaw());
        root.addProperty("pzBuild", gameBuild.getRaw());
        root.addProperty("javaVersion", System.getProperty("java.version"));
        root.addProperty("javaVendor", System.getProperty("java.vendor"));
        root.addProperty("os", System.getProperty("os.name") + " " + System.getProperty("os.version")
                + " (" + System.getProperty("os.arch") + ")");
        root.addProperty("environment", environment.name());
        root.addProperty("gameRoot", gameRoot.toString());
        root.addProperty("zomboidHome", zomboidHome.toString());
        root.addProperty("agentActive", agentActive);
        root.addProperty("safeMode", safeMode);
        root.add("nativeCrash", GSON.toJsonTree(NativeCrashDiagnostics.capture()));
        root.add("gameHookPreflight", GSON.toJsonTree(gameHooks));
        if (compatibilityFallback != null) {
            root.addProperty("compatibilitySafeModeReason", redact(compatibilityFallback));
        }
        root.add("startupPayloadGuard", GSON.toJsonTree(startupPayloadGuard));
        if (failureCause != null) {
            root.addProperty("failureCause", redact(failureCause));
        }

        JsonArray pluginArr = new JsonArray();
        JsonObject dependencyGraph = new JsonObject();
        for (PluginContainerImpl p : plugins) {
            JsonObject po = new JsonObject();
            po.addProperty("id", p.getId());
            po.addProperty("version", p.getVersion().getRaw());
            po.addProperty("state", p.getState().name());
            po.addProperty("sha256", p.getSha256());
            po.addProperty("environment", p.getEnvironment().name());
            po.addProperty("transforming", p.isTransforming());
            po.addProperty("required", p.isRequired());
            po.addProperty("enabled", p.isEnabled());
            po.addProperty("jar", p.getJarPath().toString());
            po.addProperty("signatureState", "UNVERIFIED_AT_RUNTIME");
            if (p.getSkipReason() != null) {
                po.addProperty("skipReason", p.getSkipReason());
            }
            pluginArr.add(po);
            JsonObject dependencies = new JsonObject();
            p.getManifest().getDepends().forEach(dependencies::addProperty);
            dependencyGraph.add(p.getId(), dependencies);
        }
        root.add("plugins", pluginArr);
        root.add("dependencyGraph", dependencyGraph);

        JsonArray transforms = new JsonArray();
        if (transformationResults != null) {
            transformationResults.forEach(transforms::add);
        }
        root.add("transformationResults", transforms);

        JsonObject mixin = new JsonObject();
        mixin.addProperty("runtimeVersion", FJLMixinBootstrap.RUNTIME_VERSION);
        mixin.addProperty("initialized", FJLMixinBootstrap.isInitialized());
        JsonArray mixinConfigs = new JsonArray();
        FJLMixinBootstrap.getRegisteredConfigs().forEach(mixinConfigs::add);
        mixin.add("registeredConfigs", mixinConfigs);
        root.add("mixin", mixin);

        LuaBridgeFacade bridge = LuaBridgeFacade.INSTANCE;
        JsonObject multiplayer = new JsonObject();
        multiplayer.addProperty("protocolVersion", bridge.getProtocolVersion());
        multiplayer.addProperty("luaBridgeBound", LuaBridgeBootstrap.isBound());
        multiplayer.addProperty("serverEnforcementConfigured", bridge.isServerEnforcementConfigured());
        multiplayer.addProperty("serverDigest", bridge.getServerDigest());
        multiplayer.addProperty("handshakeTimeoutMs", bridge.getHandshakeTimeoutMillis());
        multiplayer.addProperty("trustBoundary", "COMPATIBILITY_NOT_ANTI_CHEAT");
        root.add("multiplayer", multiplayer);

        JsonArray startupFiles = new JsonArray();
        Path backupDir = gameRoot.resolve(LoaderConstants.LOADER_DIR_NAME).resolve("backups");
        if (Files.isDirectory(backupDir)) {
            try (var files = Files.list(backupDir)) {
                for (Path metadata : files.filter(p -> p.getFileName().toString().endsWith(".meta")).toList()) {
                    for (String line : Files.readAllLines(metadata, StandardCharsets.UTF_8)) {
                        if (line.startsWith("source=")) {
                            startupFiles.add(redact(line.substring("source=".length())));
                            break;
                        }
                    }
                }
            }
        }
        root.add("startupFilesRecordedByInstaller", startupFiles);

        Path out = diagnosticsDir.resolve("fjl-diagnostics.json");
        Files.writeString(out, GSON.toJson(root), StandardCharsets.UTF_8);
    }

    private static String redact(String text) {
        if (text == null) {
            return null;
        }
        return text
                .replaceAll("(?i)(password|token|secret|authorization)=\\S+", "$1=***")
                .replaceAll("(?i)(ftp|sftp)://[^\\s]+", "$1://***");
    }
}
