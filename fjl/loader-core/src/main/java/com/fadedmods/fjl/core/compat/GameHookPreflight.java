package com.fadedmods.fjl.core.compat;

import com.fadedmods.fjl.api.FJLEnvironment;
import com.fadedmods.fjl.api.FJLLogger;
import com.fadedmods.fjl.core.enabled.SelectionGuardTransformer;
import com.fadedmods.fjl.core.enabled.WorldSelectionGuardTransformer;
import com.fadedmods.fjl.core.server.CoopServerLaunchTransformer;
import com.fadedmods.fjl.transform.InstalledClassOverrideStage;
import com.fadedmods.fjl.transform.TransformEngine;
import com.fadedmods.fjl.transform.compat.CompatibilityRegistry;

import java.io.IOException;
import java.nio.file.Path;
import java.util.ArrayList;
import java.util.List;
import java.util.function.Consumer;
import java.util.jar.JarFile;

/** Preflights loader-owned hooks before installing code that may reject a game class on drift. */
public final class GameHookPreflight {
    public record Check(String hook, boolean required, boolean compatible, String detail) {}

    private GameHookPreflight() {}

    public static List<Check> inspect(Path gameJar, CompatibilityRegistry profile, FJLEnvironment side,
                                      InstalledClassOverrideStage overrides, FJLLogger logger) {
        List<Check> checks = new ArrayList<>();
        try (var jar = new JarFile(gameJar.toFile(), false)) {
            // Standalone harnesses and older exploded layouts can supply only version.txt.
            if (jar.getJarEntry("zombie/core/Core.class") == null) {
                return List.of();
            }
            if (profile.getHooks().stream().noneMatch(hook -> hook.id().equals("fjl.lua_bridge_bind"))) {
                checks.add(new Check("fjl.lua_bridge_bind", true, false, "No Lua bridge hook in the build profile"));
            }
            for (var hook : profile.getHooks()) {
                check(checks, hook.id(), hook.className().replace('.', '/'), hook.required(), jar, overrides,
                        bytes -> TransformEngine.verifyHook(hook, bytes));
            }
            if (side == FJLEnvironment.CLIENT) {
                var coop = new CoopServerLaunchTransformer(logger);
                var selection = new SelectionGuardTransformer(logger);
                var world = new WorldSelectionGuardTransformer(logger);
                check(checks, "co-op child launch", CoopServerLaunchTransformer.TARGET, true, jar, overrides, coop::apply);
                check(checks, "multiplayer world selection", SelectionGuardTransformer.TARGET, true, jar, overrides, selection::verify);
                check(checks, "singleplayer world creation", WorldSelectionGuardTransformer.CREATE_TARGET, true, jar, overrides, world::verify);
                check(checks, "singleplayer world load", WorldSelectionGuardTransformer.LOAD_TARGET, true, jar, overrides, world::verify);
            }
        } catch (IOException | RuntimeException failure) {
            checks.add(new Check("game JAR", true, false, failure.toString()));
        }
        return List.copyOf(checks);
    }

    private static void check(List<Check> checks, String hook, String target, boolean required, JarFile jar,
                              InstalledClassOverrideStage overrides, Consumer<byte[]> verifier) {
        try {
            verifier.accept(overrides.readTarget(target, jar));
            checks.add(new Check(hook, required, true, target));
        } catch (IOException | RuntimeException failure) {
            checks.add(new Check(hook, required, false, failure.toString()));
        }
    }
}
