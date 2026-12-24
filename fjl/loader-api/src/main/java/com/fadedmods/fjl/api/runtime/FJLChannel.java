package com.fadedmods.fjl.api.runtime;

import java.util.Map;

/** Uses PZ commands. Server peer is the actual player object; client peer must be null (the server). */
public interface FJLChannel extends AutoCloseable {
    /** Exchange the exact schema before sending data. No polling, retries or unbounded pending queue. */
    void negotiate(Object peer);
    boolean isReady(Object peer);
    /** False means not negotiated or rate-limited. Caller decides when/if to send a new snapshot. */
    boolean send(Object peer, Map<String, Object> payload);
    void forget(Object peer);
    @Override void close();
}
