package bridgeprobe.actors;

import com.fadedmods.fjl.api.FJLContext;
import com.fadedmods.fjl.api.FJLPlugin;
import com.fadedmods.fjl.api.runtime.FJLRuntime.ValueType;
import java.util.List;
import java.util.Locale;
import pzre.bridge.NativeActors;
import pzre.bridge.NativeWorld;
import zombie.GameWindow;
import zombie.characters.IsoGameCharacter;
import zombie.characters.IsoPlayer;

/** Compiles its zombie.* calls against stock Project Zomboid. */
public final class NativeActorPlugin implements FJLPlugin {
    private IsoPlayer previousPlayer;
    private long previousWorld = -1;
    private long startedWorld = -1;
    private long sequence;

    @Override
    public void onLoad(FJLContext context) {
        require(IsoPlayer.getInstance() == null && NativeWorld.enableCapture(), "Native capture startup failed");
        var runtime = context.getRuntime();
        runtime.on("OnGameStart", args -> startedWorld = NativeActors.localPlayer().world());
        runtime.export("actor", List.of(), args -> actor());
        runtime.export("exert", List.of(ValueType.NUMBER), args -> exert(((Number) args.get(0)).floatValue()));
        runtime.export("scene", List.of(), args -> scene());
    }

    private String actor() {
        IsoPlayer player = IsoPlayer.getInstance();
        var state = NativeActors.localPlayer();
        require(player != null && state != null && IsoPlayer.numPlayers == 1 && player.isLocalPlayer()
                && player.getPlayerNum() == 0 && Thread.currentThread() == GameWindow.gameThread,
                "The native player was not published on the game thread");
        require(startedWorld == state.world(), "FJL did not enter the current world");
        if (previousPlayer != null && previousWorld != state.world()) {
            require(previousPlayer != player, "Reload reused the previous player handle");
            boolean retired = false;
            try {
                previousPlayer.getX();
            } catch (IllegalStateException expected) {
                retired = true;
            }
            require(retired, "A player handle remained live after its world closed");
            System.out.println("Java actor probe retired the previous player handle on reload");
        } else if (previousPlayer != null) {
            require(previousPlayer == player, "A second player handle was created in the same world");
        }
        previousPlayer = player;
        previousWorld = state.world();

        IsoGameCharacter character = player;
        require(character.getX() == state.x() && character.getY() == state.y() && character.getZ() == state.z()
                && character.getHealth() == state.health() && character.isDead() == state.dead()
                && character.isAlive() != state.dead(), "Stock Java actor methods disagree with the native sample");
        var vehicle = character.getVehicle();
        require(vehicle == null ? state.vehicleId() == 0 && state.seat() == -1
                : vehicle.getId() == (short) state.vehicleId() && state.seat() >= 0,
                "Stock vehicle and native occupant seat disagree");
        var direction = character.getDir();
        var forward = direction.ToVector();
        require(forward.x * state.forwardX() + forward.y * state.forwardY()
                >= 0.9 * Math.hypot(state.forwardX(), state.forwardY()), "Stock facing vector disagrees with the fork");
        return String.format(Locale.ROOT, "%.3f|%.3f|%.3f|%.3f|%.4f|%s|%d|%d|%s", character.getX(), character.getY(),
                character.getZ(), character.getHealth(), state.endurance(), direction, state.world(),
                state.seat(), Integer.toUnsignedString(state.vehicleId()));
    }

    private static double exert(float amount) {
        var before = NativeActors.localPlayer();
        IsoGameCharacter character = IsoPlayer.getInstance();
        character.exert(amount);
        return before.endurance() - NativeActors.localPlayer().endurance();
    }

    private String scene() {
        var frame = NativeWorld.captureAfter(sequence);
        if (frame == null)
            return "";
        require(frame.sequence() > sequence && Float.isFinite(frame.zoom()) && frame.zoom() > 0,
                "Invalid native render frame");
        sequence = frame.sequence();
        var state = NativeActors.localPlayer();
        int x = (int) Math.floor(state.x() / NativeWorld.TILES_PER_CHUNK);
        int y = (int) Math.floor(state.y() / NativeWorld.TILES_PER_CHUNK);
        for (var chunk : frame.chunks()) {
            if (chunk.x() == x && chunk.y() == y) {
                var tiles = chunk.tiles();
                require(chunk.records().isReadOnly() && tiles.size() >= 64 && !tiles.get(0).spriteIds().isEmpty(),
                        "The renderer did not stream a valid player chunk");
                return String.format(Locale.ROOT, "%.3f|%.3f|%d|%d|%d|%d", frame.cameraX(), frame.cameraY(), x, y,
                        tiles.size(), frame.sequence());
            }
        }
        return "";
    }

    private static void require(boolean condition, String message) {
        if (!condition)
            throw new IllegalStateException(message);
    }
}
