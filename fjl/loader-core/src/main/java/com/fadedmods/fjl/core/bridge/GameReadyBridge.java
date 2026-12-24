package com.fadedmods.fjl.core.bridge;

import com.fadedmods.fjl.core.LoaderEngine;

/**
 * Narrow static bridge invoked by bytecode hooks when the game becomes ready.
 * Safe to call multiple times.
 */
public final class GameReadyBridge {

    private GameReadyBridge() {
    }

    public static void onGameReady() {
        LoaderEngine engine = LoaderEngine.getInstance();
        if (engine != null) {
            engine.notifyGameReady();
        }
    }
}
