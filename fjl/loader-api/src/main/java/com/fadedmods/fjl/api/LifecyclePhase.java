package com.fadedmods.fjl.api;

/**
 * Ordered loader lifecycle phases.
 */
public enum LifecyclePhase {
    AGENT_START,
    DISCOVERY,
    DEPENDENCY_RESOLUTION,
    TRANSFORM_REGISTRATION,
    PLUGIN_LOAD,
    GAME_BOOTSTRAP,
    GAME_READY,
    SHUTDOWN
}
