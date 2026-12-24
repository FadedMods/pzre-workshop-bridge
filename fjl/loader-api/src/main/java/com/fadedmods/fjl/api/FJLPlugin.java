package com.fadedmods.fjl.api;

/**
 * Entry point for an FJL Java plugin.
 * <p>
 * Implementations must provide a public no-arg constructor.
 * Lifecycle is invoked by the loader on the main application thread
 * unless otherwise documented for a specific event.
 */
public interface FJLPlugin {

    /**
     * Called once after the plugin class is loaded and dependencies are available.
     * Configuration, service registration, and event listeners should be set up here.
     */
    void onLoad(FJLContext context) throws Exception;

    /**
     * Called after all plugins have completed {@link #onLoad}.
     */
    default void onEnable() throws Exception {
    }

    /**
     * Called when the game reaches a ready state (after bootstrap hooks fire).
     * On dedicated servers this is after the server environment is initialized.
     */
    default void onGameReady() throws Exception {
    }

    /**
     * Called when the plugin is being disabled (orderly unload or safe shutdown).
     */
    default void onDisable() throws Exception {
    }

    /**
     * Called during JVM/game shutdown. Prefer {@link #onDisable} for cleanup
     * that can throw; this method should still attempt best-effort cleanup.
     */
    default void onShutdown() throws Exception {
    }
}
