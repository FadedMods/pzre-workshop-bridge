package pzre.bridge;

import zombie.GameWindow;
import zombie.characters.IsoPlayer;

/** Receives the render transaction for one live local actor. */
public final class NativeActorRagdolls {
    private static volatile boolean supported;
    private static IsoPlayer owner;
    private static long world;

    private NativeActorRagdolls() {}

    public static boolean isSupported() { return supported; }

    private static void enable() { supported = true; }

    private static IsoPlayer currentPlayer(long revision) {
        if (!supported || Thread.currentThread() != GameWindow.gameThread) return null;
        var state = NativeActors.localPlayer();
        return state != null && state.world() == revision ? NativeActors.playerInstance() : null;
    }

    private static boolean eligible(long revision) {
        var player = currentPlayer(revision);
        return player != null && player.canRagdoll();
    }

    private static void committed(long revision, boolean sleeping, float seconds) {
        var player = currentPlayer(revision);
        if (player == null) return;
        if (owner != player) {
            leave();
            owner = player;
            world = revision;
            player.onRagdollSimulationStarted();
            System.out.println("Native ragdoll pose committed for local actor");
        }
        var controller = player.getRagdollController();
        if (controller != null) {
            boolean wasSleeping = controller.isSimulationSleeping();
            controller.acceptNativePose(sleeping);
            controller.postUpdate(seconds);
            if (sleeping && !wasSleeping) System.out.println("Native ragdoll reached rest");
        }
    }

    private static void release(long revision) {
        if (owner != null && world == revision) leave();
    }

    static void leave() {
        if (owner == null) return;
        var player = owner;
        owner = null;
        world = 0;
        player.releaseRagdollController();
        System.out.println("Native ragdoll released");
    }
}
