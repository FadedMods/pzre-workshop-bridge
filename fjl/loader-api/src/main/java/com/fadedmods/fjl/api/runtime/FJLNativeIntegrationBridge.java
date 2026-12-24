package com.fadedmods.fjl.api.runtime;

import com.fadedmods.fjl.api.FJLContext;

import java.nio.ByteBuffer;
import java.util.Optional;

/** Versioned frame service for native integrations owned by the loader. */
public interface FJLNativeIntegrationBridge {
    int ABI_VERSION = 1;

    Optional<FrameLease> acquire();

    /** Claim the client-world producer for the owning FPE plugin context. */
    Optional<Publisher> claimPublisher(FJLContext owner);

    interface Publisher extends AutoCloseable {
        long beginWorld();
        boolean publish(ByteBuffer packet);
        void endWorld();

        @Override
        void close();
    }

    interface FrameLease extends AutoCloseable {
        long worldGeneration();
        long simulationTick();

        /** Direct little-endian packet valid until the lease is closed. */
        ByteBuffer packet();

        @Override
        void close();
    }
}
