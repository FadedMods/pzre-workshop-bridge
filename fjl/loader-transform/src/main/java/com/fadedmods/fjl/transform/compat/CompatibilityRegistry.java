package com.fadedmods.fjl.transform.compat;

import com.fadedmods.fjl.api.FJLGameBuild;
import com.fadedmods.fjl.api.FJLLogger;
import com.google.gson.JsonArray;
import com.google.gson.JsonElement;
import com.google.gson.JsonObject;
import com.google.gson.JsonParser;

import java.io.InputStream;
import java.io.InputStreamReader;
import java.nio.charset.StandardCharsets;
import java.nio.file.Files;
import java.nio.file.Path;
import java.util.ArrayList;
import java.util.List;

/**
 * Loads build-specific hook definitions from classpath or external compatibility files.
 */
public final class CompatibilityRegistry {

    private final List<HookDefinition> hooks;
    private final String matchedBuild;

    public CompatibilityRegistry(List<HookDefinition> hooks, String matchedBuild) {
        this.hooks = List.copyOf(hooks);
        this.matchedBuild = matchedBuild;
    }

    public List<HookDefinition> getHooks() {
        return hooks;
    }

    public String getMatchedBuild() {
        return matchedBuild;
    }

    public static CompatibilityRegistry load(FJLLogger logger, FJLGameBuild build) {
        return load(logger, build, Path.of("."));
    }

    public static CompatibilityRegistry load(FJLLogger logger, FJLGameBuild build, Path gameRoot) {
        List<String> candidates = List.of(
                "compatibility/" + majorMinor(build) + ".json",
                "fjl-compatibility/" + majorMinor(build) + ".json"
        );

        // External file next to game / loader home
        Path external = gameRoot.resolve("compatibility").resolve(majorMinor(build) + ".json");
        if (Files.isRegularFile(external)) {
            try {
                String json = Files.readString(external, StandardCharsets.UTF_8);
                CompatibilityRegistry reg = parse(json, build, logger);
                logger.info("Loaded compatibility registry from " + external);
                return reg;
            } catch (Exception e) {
                logger.warn("Failed loading external compatibility file " + external, e);
            }
        }

        ClassLoader cl = CompatibilityRegistry.class.getClassLoader();
        for (String resource : candidates) {
            try (InputStream in = cl.getResourceAsStream(resource)) {
                if (in == null) {
                    continue;
                }
                try (InputStreamReader reader = new InputStreamReader(in, StandardCharsets.UTF_8)) {
                    JsonObject root = JsonParser.parseReader(reader).getAsJsonObject();
                    CompatibilityRegistry reg = fromJson(root, build, logger);
                    logger.info("Loaded compatibility registry resource " + resource
                            + " (matcher=" + reg.getMatchedBuild() + ", hooks=" + reg.getHooks().size() + ")");
                    return reg;
                }
            } catch (Exception e) {
                logger.warn("Failed loading compatibility resource " + resource, e);
            }
        }

        logger.warn("No compatibility registry found for build " + build + " — no game hooks registered");
        return new CompatibilityRegistry(List.of(), "none");
    }

    private static CompatibilityRegistry parse(String json, FJLGameBuild build, FJLLogger logger) {
        JsonObject root = JsonParser.parseString(json).getAsJsonObject();
        return fromJson(root, build, logger);
    }

    private static CompatibilityRegistry fromJson(JsonObject root, FJLGameBuild build, FJLLogger logger) {
        String matcher = root.has("pzBuildMatcher") ? root.get("pzBuildMatcher").getAsString() : "*";
        if (!build.matches(matcher) && !matcher.equals("*")) {
            throw new IllegalArgumentException(
                    "Compatibility file matcher " + matcher + " does not match detected build " + build);
        }
        List<HookDefinition> hooks = new ArrayList<>();
        if (root.has("hooks") && root.get("hooks").isJsonArray()) {
            JsonArray arr = root.getAsJsonArray("hooks");
            for (JsonElement el : arr) {
                JsonObject h = el.getAsJsonObject();
                hooks.add(new HookDefinition(
                        h.get("id").getAsString(),
                        h.get("className").getAsString(),
                        h.get("methodName").getAsString(),
                        h.has("methodDescriptor") ? h.get("methodDescriptor").getAsString() : "*",
                        h.has("fingerprint") && !h.get("fingerprint").isJsonNull()
                                ? h.get("fingerprint").getAsString() : null,
                        !h.has("required") || h.get("required").getAsBoolean(),
                        parseMode(h.has("insertMode") ? h.get("insertMode").getAsString() : "HEAD_LOG"),
                        h.has("note") ? h.get("note").getAsString() : ""
                ));
            }
        }
        return new CompatibilityRegistry(hooks, matcher);
    }

    private static HookDefinition.InsertMode parseMode(String mode) {
        try {
            return HookDefinition.InsertMode.valueOf(mode);
        } catch (Exception e) {
            return HookDefinition.InsertMode.HEAD_LOG;
        }
    }

    private static String majorMinor(FJLGameBuild build) {
        String v = build.getVersion();
        String[] p = v.split("\\.");
        if (p.length >= 2) {
            return p[0] + "." + p[1];
        }
        return v;
    }
}
