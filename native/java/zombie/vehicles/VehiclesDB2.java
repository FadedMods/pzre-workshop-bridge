package zombie.vehicles;

import zombie.iso.IsoChunk;

/** Queued vehicle chunk loads. */
public final class VehiclesDB2 {
    public static final class VehicleBuffer {
    }

    public static final class QueueLoadChunk {
        public void vehicleLoaded(VehicleBuffer buffer) {}

        public void vehicleLoaded(IsoChunk chunk, VehicleBuffer buffer) {}
    }

    public void vehicleLoaded(IsoChunk chunk, VehicleBuffer buffer) {}

    public static final class WorldStreamerThread {
        public void vehicleLoaded(IsoChunk chunk, VehicleBuffer buffer) {}
    }
}
