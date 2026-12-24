package com.fadedmods.fjl.api.event;

import com.fadedmods.fjl.api.LifecyclePhase;

/**
 * Published when the loader advances through lifecycle phases.
 */
public final class LifecycleEvent {

    private final LifecyclePhase phase;

    public LifecycleEvent(LifecyclePhase phase) {
        this.phase = phase;
    }

    public LifecyclePhase getPhase() {
        return phase;
    }

    @Override
    public String toString() {
        return "LifecycleEvent{" + phase + "}";
    }
}
