package bridgeprobe.vehicles;

import java.io.IOException;
import java.nio.ByteBuffer;
import java.util.List;
import com.fadedmods.fjl.api.FJLContext;
import com.fadedmods.fjl.api.FJLPlugin;
import pzre.bridge.NativeActors;
import pzre.bridge.VehiclePassengerDelta;
import zombie.characters.IsoPlayer;
import zombie.core.network.ByteBufferReader;

public final class StockVehiclePassengerDeltaProbe implements FJLPlugin {
    private long world;
    private int vehicleId;
    private int driverSeat;
    private short stockVehicleId;
    private boolean exited;

    @Override public void onLoad(FJLContext context) {
        context.getRuntime().export("sample", List.of(), arguments -> sample());
    }

    private String sample() {
        var state = NativeActors.localPlayer();
        var player = IsoPlayer.getInstance();
        if (state == null || player == null || exited) return "";
        if (vehicleId == 0) {
            if (player.getVehicle() == null || state.seat() < 0) return "";
            int candidate = state.vehicleId();
            var vehicle = NativeActors.vehicleData(candidate);
            var roster = NativeActors.vehiclePassengerPlayers(candidate);
            if (vehicle == null || roster == null) return "";

            short peerId = player.getOnlineID();
            int localSeat = state.seat();
            int localPlayer = Short.toUnsignedInt(peerId);
            int token = vehicle.occupantIds().get(localSeat);
            if (peerId < 0 || roster.get(localSeat) != localPlayer || token == 0 ||
                    player.getVehicle().getCharacter(localSeat) != player)
                throw new IllegalStateException("Native vehicle occupant did not resolve to the attached Java player");
            var script = player.getVehicle().getScript();
            if (script == null) throw new IllegalStateException("No Java vehicle script for the active CarNormal");
            System.out.println("Native vehicle script probe " + script.getFullName() +
                " wheel friction " + script.getWheelFriction() + " suspension damping " + script.getSuspensionDamping() +
                " suspension compression " + script.getSuspensionCompression());
            if (!"Base.CarNormal".equals(player.getVehicle().getScriptName()) ||
                    !"Base.CarNormal".equals(script.getFullName()) ||
                    script.getWheelFriction() != 1.4f || script.getSuspensionDamping() != 2.88f ||
                    script.getSuspensionCompression() != 3.83f)
                throw new IllegalStateException("The Java vehicle script did not match the pinned CarNormal definition");
            short wireId = player.getVehicle().getId();
            var packet = VehiclePassengerDelta.fromNativeVehicle(wireId, 0f, vehicle,
                seatToken -> seatToken == token ? peerId : null);
            var decoded = roundTrip(packet);
            if (decoded.passengers().get(localSeat) != peerId || token == peerId)
                throw new IllegalStateException("The occupied slot did not translate from native token to stock online ID");
            vehicleId = candidate;
            driverSeat = localSeat;
            stockVehicleId = wireId;
            world = state.world();
            return "Driver native vehicle " + Integer.toUnsignedString(vehicleId) + " seat " + driverSeat +
                " native token " + token + " stock online ID " + peerId;
        }
        if (state.world() != world || state.vehicleId() != 0) return "";
        var vehicle = NativeActors.vehicleData(vehicleId);
        var roster = NativeActors.vehiclePassengerPlayers(vehicleId);
        if (vehicle == null || roster == null || vehicle.occupantIds().get(driverSeat) != 0) return "";
        if (roster.get(driverSeat) != -1)
            throw new IllegalStateException("Canonical roster retained a player in an empty native seat");
        var packet = VehiclePassengerDelta.fromNativeVehicle(stockVehicleId, 0f, vehicle, seatToken -> null);
        if (roundTrip(packet).passengers().get(driverSeat) != VehiclePassengerDelta.EMPTY_SEAT)
            throw new IllegalStateException("The stock packet did not encode the new empty seat");
        exited = true;
        return "Driver exited native vehicle " + Integer.toUnsignedString(vehicleId) + " seat " + driverSeat +
            " stock passenger " + VehiclePassengerDelta.EMPTY_SEAT;
    }

    private static VehiclePassengerDelta roundTrip(VehiclePassengerDelta source) {
        ByteBuffer buffer = ByteBuffer.allocate(64);
        source.write(buffer);
        buffer.flip();
        try {
            VehiclePassengerDelta decoded = VehiclePassengerDelta.read(new ByteBufferReader(buffer));
            if (!decoded.equals(source) || buffer.hasRemaining())
                throw new IllegalStateException("Vehicle passenger round-trip changed the sampled state");
            return decoded;
        } catch (IOException failure) {
            throw new IllegalStateException("Vehicle passenger round-trip failed", failure);
        }
    }
}
