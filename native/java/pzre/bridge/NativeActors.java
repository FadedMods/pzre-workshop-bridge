package pzre.bridge;

import java.util.ArrayList;
import java.util.HashMap;
import java.util.List;
import java.util.Map;
import zombie.GameWindow;
import zombie.characters.IsoGameCharacter;
import zombie.characters.IsoPlayer;
import zombie.iso.IsoCamera;
import zombie.iso.IsoCell;
import zombie.network.GameClient;
import zombie.network.GameServer;
import zombie.scripting.objects.VehicleScript;
import zombie.vehicles.BaseVehicle;

/** Publishes the local player from the fork's completed simulation frame. */
public final class NativeActors {
    private NativeActors() {}

    public record PlayerState(long world, float x, float y, float z, float forwardX, float forwardY,
                              float health, float endurance, boolean dead, int vehicleId, int seat,
                              boolean asleep, float timeOfDay, double worldAgeHours) {}
    private record Frame(IsoPlayer player, PlayerState state, BaseVehicle vehicle, int actorStatus,
                         short onlineId, String name, boolean ghost) {}
    public record VehicleData(int id, float x, float y, float z, int passengerCount, List<Integer> occupantIds) {}
    private record VehicleFrame(Frame actorFrame, List<VehicleData> rows, Map<Integer, VehicleData> byId,
                                Map<Integer, List<Integer>> passengerPlayers) {}
    private static volatile Frame current;
    private static volatile VehicleFrame vehicles;
    private static volatile long completedFrame;

    /** The latest completed state, or null while the native world is closed. */
    public static PlayerState localPlayer() {
        Frame frame = current;
        return frame == null ? null : frame.state();
    }

    public static long simulationFrame() {
        return current == null ? 0 : completedFrame;
    }

    static void completeSimulationFrame() { ++completedFrame; }

    static void preupdateCharacters(long world) {
        Frame frame = current;
        if (!NativeWorldLifecycle.hasActorCallback(NativeWorldLifecycle.CHARACTER_PREUPDATE) ||
            frame == null || frame.state().world() != world) return;
        if (!frame.state().dead()) frame.player().preupdate();
        var cell = IsoCell.getInstance();
        if (cell != null) {
            for (var survivor : cell.getSurvivorList()) if (!survivor.isDead()) survivor.preupdate();
        }
    }

    public static IsoPlayer playerInstance() {
        Frame frame = current;
        return frame == null ? null : frame.player();
    }

    public static short playerOnlineId(IsoPlayer player) {
        Frame frame = current;
        return frame == null || frame.player() != player ? -1 : frame.onlineId();
    }

    public static String playerName(IsoPlayer player) {
        Frame frame = current;
        return frame == null || frame.player() != player ? "" : frame.name();
    }

    public static boolean playerGhost(IsoPlayer player) {
        Frame frame = current;
        return frame != null && frame.player() == player && frame.ghost();
    }

    public static List<VehicleData> vehicleSnapshot() { return readVehicles().rows(); }

    public static VehicleData vehicleData(int id) { return readVehicles().byId().get(id); }

    public static VehicleScript vehicleScript(int id) {
        Frame frame = current;
        return frame == null ? null : readVehicleScript(frame.state().world(), id);
    }

    /** Native roster IDs by seat. Empty seats are -1. Null means the roster or seat state is incomplete. */
    public static List<Integer> vehiclePassengerPlayers(int nativeVehicleId) {
        return readVehicles().passengerPlayers().get(nativeVehicleId);
    }

    private static VehicleFrame readVehicles() {
        final int wordsPerVehicle = 21;
        final int occupantOffset = 5;
        final int playerOffset = 13;
        Frame actorFrame = current;
        VehicleFrame cached = vehicles;
        if (cached != null && cached.actorFrame() == actorFrame) return cached;
        if (actorFrame == null || Thread.currentThread() != GameWindow.gameThread)
            return new VehicleFrame(actorFrame, List.of(), Map.of(), Map.of());
        int[] rows = vehicleRows(actorFrame.state().world());
        if (rows == null || rows.length % wordsPerVehicle != 0)
            return new VehicleFrame(actorFrame, List.of(), Map.of(), Map.of());
        var positions = new ArrayList<VehicleData>(rows.length / wordsPerVehicle);
        var byId = new HashMap<Integer, VehicleData>();
        var passengerPlayers = new HashMap<Integer, List<Integer>>();
        for (int offset = 0; offset < rows.length; offset += wordsPerVehicle) {
            int count = rows[offset + 4];
            if (count < 0 || count > 8) continue;
            var occupants = new ArrayList<Integer>(count);
            for (int index = 0; index < count; ++index) occupants.add(rows[offset + occupantOffset + index]);
            var view = new VehicleData(rows[offset], Float.intBitsToFloat(rows[offset + 1]),
                    Float.intBitsToFloat(rows[offset + 2]), Float.intBitsToFloat(rows[offset + 3]),
                    count, List.copyOf(occupants));
            positions.add(view);
            byId.put(view.id(), view);
            if (rows[offset + playerOffset] >= -1) {
                var players = new ArrayList<Integer>(count);
                for (int index = 0; index < count; ++index) players.add(rows[offset + playerOffset + index]);
                passengerPlayers.put(view.id(), List.copyOf(players));
            }
        }
        var result = new VehicleFrame(actorFrame, List.copyOf(positions), Map.copyOf(byId), Map.copyOf(passengerPlayers));
        vehicles = result;
        return result;
    }

    private static boolean canSpotLocalPlayer(long world) {
        Frame frame = current;
        IsoCell cell = IsoCell.getInstance();
        return frame == null || frame.state().world() != world || cell == null ||
                cell.acceptsZombieTarget(frame.player());
    }

    private static boolean wantsZombieUpdates() {
        return NativeWorldLifecycle.hasActorCallback(NativeWorldLifecycle.ZOMBIE_UPDATE);
    }

    private static void updateCompletedZombies(long world, int[] ids) {
        Frame frame = current;
        IsoCell cell = IsoCell.getInstance();
        if (frame != null && frame.state().world() == world && cell != null)
            cell.updateCompletedZombies(ids);
    }

    public static void syncRenderCamera(long world) {
        Frame frame = current;
        var camera = IsoCamera.frameState;
        if (frame == null || frame.state().world() != world) {
            camera.camCharacter = null;
            camera.camCharacterSquare = null;
            camera.camCharacterRoom = null;
            return;
        }
        camera.set(0);
    }

    public static PlayerState stateFor(IsoGameCharacter character) { return frameFor(character).state(); }

    public static int actorStatus(IsoGameCharacter character) {
        Frame frame = current;
        return frame == null || frame.player() != character ? -1 : frame.actorStatus();
    }

    static void updateLocalHealth(long world, float health, boolean dead) {
        Frame frame = current;
        if (frame == null || frame.state().world() != world) return;
        PlayerState state = frame.state();
        current = new Frame(frame.player(), new PlayerState(world, state.x(), state.y(), state.z(),
                state.forwardX(), state.forwardY(), health, state.endurance(), dead, state.vehicleId(), state.seat(),
                state.asleep(), state.timeOfDay(), state.worldAgeHours()), frame.vehicle(), frame.actorStatus(),
                frame.onlineId(), frame.name(), frame.ghost());
    }

    public static BaseVehicle vehicleFor(IsoGameCharacter character) { return frameFor(character).vehicle(); }

    public static int vehicleSeat(BaseVehicle vehicle, IsoGameCharacter character) {
        Frame frame = current;
        return frame == null || frame.vehicle() != vehicle || frame.player() != character ? -1 : frame.state().seat();
    }

    public static IsoGameCharacter vehicleOccupant(BaseVehicle vehicle, int seat) {
        Frame frame = current;
        return frame == null || frame.vehicle() != vehicle || frame.state().seat() != seat ? null : frame.player();
    }

    private static Frame frameFor(IsoGameCharacter character) {
        Frame frame = current;
        if (frame == null || frame.player() != character)
            throw new IllegalStateException("Character handle belongs to a different native world or player");
        return frame;
    }

    /** Called by the stock character method on the simulation thread. */
    public static void exert(IsoGameCharacter character, float amount) {
        if (!Float.isFinite(amount))
            throw new IllegalArgumentException("Endurance change must be finite");
        Frame frame = frameFor(character);
        PlayerState state = frame.state();
        float endurance = changeEndurance(state.world(), amount);
        if (Float.isNaN(endurance))
            throw new IllegalStateException("Endurance edits require the current local player in single-player");
        current = new Frame(frame.player(), new PlayerState(state.world(), state.x(), state.y(), state.z(),
                state.forwardX(), state.forwardY(), state.health(), endurance, state.dead(), state.vehicleId(),
                state.seat(), state.asleep(), state.timeOfDay(), state.worldAgeHours()), frame.vehicle(), frame.actorStatus(),
                frame.onlineId(), frame.name(), frame.ghost());
    }

    private static void publish(long world, int networkRole, float x, float y, float z, float forwardX,
                                float forwardY, float health, float endurance, boolean dead, int vehicleId, int seat,
                                float vehicleSpeed, boolean asleep, float timeOfDay, double worldAgeHours, int actorStatus,
                                short onlineId, String name, boolean ghost, boolean sampleTargets) {
        GameWindow.gameThread = Thread.currentThread();
        GameServer.server = networkRole == 1;
        GameClient.setClient(networkRole == 2);
        Frame previous = current;
        boolean samePlayer = previous != null && previous.state().world() == world &&
                (!previous.state().dead() || dead);
        IsoPlayer player = samePlayer ? previous.player() : new IsoPlayer();
        if (!samePlayer) NativeActorRagdolls.leave();
        if (previous != null && (previous.player() != player || !GameServer.server || previous.onlineId() != onlineId))
            GameServer.IDToPlayerMap.remove(previous.onlineId(), previous.player());
        if (GameServer.server && onlineId >= 0) GameServer.IDToPlayerMap.put(onlineId, player);
        BaseVehicle vehicle = null;
        if (vehicleId != 0) {
            vehicle = samePlayer && previous.state().vehicleId() == vehicleId ? previous.vehicle() :
                    new BaseVehicle(vehicleId);
            vehicle.setSpeedKmHour(vehicleSpeed);
        }
        if (previous != null && previous.vehicle() != null && previous.vehicle() != vehicle)
            previous.vehicle().setSpeedKmHour(0.f);
        IsoPlayer.players[0] = player;
        IsoPlayer.numPlayers = 1;
        IsoCell.enterWorld(world);
        current = new Frame(player, new PlayerState(world, x, y, z, forwardX, forwardY, health, endurance, dead,
                vehicleId, seat, asleep, timeOfDay, worldAgeHours), vehicle, actorStatus,
                onlineId, name == null ? "" : name, ghost);
        if (sampleTargets) IsoCell.getInstance().sampleZombies();
    }

    private static void leaveWorld() {
        Frame previous = current;
        NativeActorRagdolls.leave();
        if (previous != null && previous.vehicle() != null) previous.vehicle().setSpeedKmHour(0.f);
        current = null;
        vehicles = null;
        if (previous != null) GameServer.IDToPlayerMap.remove(previous.onlineId(), previous.player());
        IsoPlayer.players[0] = null;
        IsoPlayer.numPlayers = 0;
        IsoCell.retire();
        GameServer.server = false;
        GameClient.setClient(false);
    }

    private static Object zombieInstance(long world, int id) {
        Frame frame = current;
        var cell = IsoCell.getInstance();
        return frame != null && frame.state().world() == world && cell != null ? cell.nativeZombies().byId(id) : null;
    }

    private static long zombieId(long world, Object object) {
        if (!(object instanceof zombie.characters.IsoZombie zombie)) return -1;
        long id = zombie.nativeId();
        return zombieInstance(world, (int) id) == zombie ? id : -1;
    }

    private static native float changeEndurance(long world, float amount);
    private static native int[] vehicleRows(long world);
    private static native VehicleScript readVehicleScript(long world, int id);
    public static native boolean emitWorldSound(long world, int x, int y, int z, int radius, int volume);
}
