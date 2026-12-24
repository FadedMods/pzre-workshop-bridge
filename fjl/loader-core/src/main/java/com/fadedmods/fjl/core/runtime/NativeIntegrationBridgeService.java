package com.fadedmods.fjl.core.runtime;

import com.fadedmods.fjl.api.FJLContext;
import com.fadedmods.fjl.api.FJLEnvironment;
import com.fadedmods.fjl.api.FJLServices;
import com.fadedmods.fjl.api.runtime.FJLNativeIntegrationBridge;

import java.nio.ByteBuffer;
import java.nio.ByteOrder;
import java.util.Optional;

/** Owns three reusable packet slots and preserves leased storage during world changes. */
public final class NativeIntegrationBridgeService implements FJLNativeIntegrationBridge, AutoCloseable {
    private static final int MAGIC = 0x31455046;
    private static final int HEADER_BYTES = 48;
    private static final int CAMERA_BYTES = 80;
    private static final int MAX_ROWS = 4096;
    private static final int ACTOR_BYTES = 32;
    private static final int MAX_GEOMETRY_VERTICES = 32768;
    private static final int MAX_GEOMETRY_INDICES = 131072;
    private static final int MAX_BYTES = HEADER_BYTES + CAMERA_BYTES + MAX_ROWS * (24 + 16 + 16)
            + 4 + MAX_ROWS * ACTOR_BYTES + 4 + MAX_GEOMETRY_VERTICES * 52 + MAX_GEOMETRY_INDICES * 4
            + 4 + 65536 * 4 + 8 + 1024 * 1024 * 4;

    private final Slot[] slots = {new Slot(), new Slot(), new Slot()};
    private Slot latest;
    private long generation;
    private long tick;
    private boolean invalidated;
    private boolean closed;
    private long issuedGeneration;
    private WorldPublisher publisher;

    public static NativeIntegrationBridgeService install(FJLServices registry, FJLEnvironment environment,
                                                         boolean safeMode) {
        if (environment != FJLEnvironment.CLIENT || safeMode || !Boolean.getBoolean("fjl.nativeIntegrationBridge"))
            return null;
        var service = new NativeIntegrationBridgeService();
        registry.register(FJLNativeIntegrationBridge.class, service);
        return service;
    }

    public static void closeIfPresent(NativeIntegrationBridgeService service) {
        if (service != null) service.close();
    }

    @Override
    public synchronized Optional<Publisher> claimPublisher(FJLContext owner) {
        if (closed || publisher != null || owner.getEnvironment() != FJLEnvironment.CLIENT || owner.isSafeMode()
                || !"faded.performance.evolution".equals(owner.getContainer().getId())) return Optional.empty();
        publisher = new WorldPublisher();
        return Optional.of(publisher);
    }

    /** Called by the loader's producer after completing a game-thread frame snapshot. */
    public synchronized boolean publish(ByteBuffer input) {
        if (closed || input == null) return false;
        ByteBuffer frame = input.slice().order(ByteOrder.LITTLE_ENDIAN);
        if (!validLayout(frame)) return false;
        long newGeneration = frame.getLong(16);
        long newTick = frame.getLong(24);
        if (newGeneration <= 0 || newTick < 0 || newGeneration < generation
                || (newGeneration == generation && (invalidated || newTick <= tick))) return false;
        for (Slot slot : slots) {
            if (slot == latest || slot.readers != 0) continue;
            slot.storage.clear().put(frame).flip();
            latest = slot;
            generation = newGeneration;
            tick = newTick;
            invalidated = false;
            return true;
        }
        return false;
    }

    @Override
    public synchronized Optional<FrameLease> acquire() {
        if (latest == null) return Optional.empty();
        latest.readers++;
        return Optional.of(new Lease(latest, generation, tick));
    }

    /** Called for load or unload before accepting frames from the next world generation. */
    public synchronized void invalidate(long worldGeneration) {
        if (worldGeneration != generation) return;
        invalidated = true;
        latest = null;
    }

    @Override
    public synchronized void close() {
        closed = true;
        publisher = null;
        latest = null;
    }

    private static boolean validLayout(ByteBuffer frame) {
        int length = frame.remaining();
        short version = frame.getShort(4);
        if (length < HEADER_BYTES + CAMERA_BYTES || length > MAX_BYTES || frame.getInt(0) != MAGIC
                || (version != ABI_VERSION && version != 2 && version != 3) || frame.getShort(6) != HEADER_BYTES
                || frame.getInt(8) != length || frame.getInt(44) != 1) return false;
        int tiles = frame.getInt(32), events = frame.getInt(36), assets = frame.getInt(40);
        if (tiles < 0 || tiles > MAX_ROWS || events < 0 || events > MAX_ROWS || assets < 0 || assets > MAX_ROWS)
            return false;
        int expected = HEADER_BYTES + tiles * 24 + events * 16 + assets * 16 + CAMERA_BYTES;
        if (version >= 2) {
            if (length < expected + 4) return false;
            int actors = frame.getInt(expected);
            if (actors < 0 || actors > MAX_ROWS) return false;
            expected += 4 + actors * ACTOR_BYTES;
        }
        if (version >= 3) {
            int vertices = frame.getInt(12);
            if (vertices < 0 || vertices > MAX_GEOMETRY_VERTICES || length < expected + 4) return false;
            int indices = frame.getInt(expected);
            if (indices < 0 || indices > MAX_GEOMETRY_INDICES) return false;
            expected += 4 + vertices * 52 + indices * 4;
            if (length < expected + 4) return false;
            int paletteFloats = frame.getInt(expected);
            if (paletteFloats < 0 || paletteFloats > 65536 || paletteFloats % 16 != 0) return false;
            expected += 4 + paletteFloats * 4;
            if (length < expected + 8) return false;
            int texWidth = frame.getInt(expected), texHeight = frame.getInt(expected + 4);
            if (texWidth < 0 || texWidth > 512 || texHeight < 0 || texHeight > 512) return false;
            expected += 8 + texWidth * texHeight * 4;
        }
        return length == expected;
    }

    private final class WorldPublisher implements Publisher {
        private long world;

        @Override
        public long beginWorld() {
            synchronized (NativeIntegrationBridgeService.this) {
                if (publisher != this) throw new IllegalStateException("Frame publisher is closed");
                endWorld();
                issuedGeneration = Math.incrementExact(Math.max(issuedGeneration, generation));
                world = issuedGeneration;
                return world;
            }
        }

        @Override
        public boolean publish(ByteBuffer packet) {
            synchronized (NativeIntegrationBridgeService.this) {
                if (publisher != this || world == 0 || packet == null || packet.remaining() < 24) return false;
                var view = packet.slice().order(ByteOrder.LITTLE_ENDIAN);
                return view.getLong(16) == world && NativeIntegrationBridgeService.this.publish(view);
            }
        }

        @Override
        public void endWorld() {
            synchronized (NativeIntegrationBridgeService.this) {
                if (publisher != this || world == 0) return;
                invalidate(world);
                world = 0;
            }
        }

        @Override
        public void close() {
            synchronized (NativeIntegrationBridgeService.this) {
                if (publisher != this) return;
                endWorld();
                publisher = null;
            }
        }
    }

    private static final class Slot {
        final ByteBuffer storage = ByteBuffer.allocateDirect(MAX_BYTES);
        int readers;
    }

    private final class Lease implements FrameLease {
        private final long leaseGeneration;
        private final long leaseTick;
        private Slot slot;

        Lease(Slot slot, long leaseGeneration, long leaseTick) {
            this.slot = slot;
            this.leaseGeneration = leaseGeneration;
            this.leaseTick = leaseTick;
        }

        @Override public long worldGeneration() { return leaseGeneration; }

        @Override public long simulationTick() { return leaseTick; }

        @Override
        public ByteBuffer packet() {
            synchronized (NativeIntegrationBridgeService.this) {
                if (slot == null) throw new IllegalStateException("Frame lease is closed");
                return slot.storage.asReadOnlyBuffer().order(ByteOrder.LITTLE_ENDIAN);
            }
        }

        @Override
        public void close() {
            synchronized (NativeIntegrationBridgeService.this) {
                if (slot == null) return;
                slot.readers--;
                slot = null;
            }
        }
    }
}
