package com.fadedmods.fjl.sdk;

/**
 * Documentation anchors for plugin developers.
 * <p>
 * Build configuration lives in {@code docs/templates/plugin-build.gradle.kts}.
 * <ul>
 *   <li>Set {@code PZ_GAME_DIR} or {@code local.properties} {@code pz.game.dir}
 *       for compileOnly access to {@code projectzomboid.jar}.</li>
 *   <li>Never commit or redistribute Project Zomboid classes.</li>
 *   <li>loader-api targets Java 17 bytecode; plugins that compile against Build 42
 *       game classes must target Java 25.</li>
 *   <li>Tasks: buildPlugin, packagePZMod, verifyNoBundledGameClasses,
 *       generatePluginManifest, calculatePluginHash (see template).</li>
 * </ul>
 */
public final class PluginDevNotes {

    public static final String LOADER_API_MODULE = "loader-api";
    public static final String MANIFEST_PATH = "META-INF/faded-java-mod.json";

    private PluginDevNotes() {
    }
}
