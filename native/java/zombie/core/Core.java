package zombie.core;

import pzre.bridge.NativeViewport;
import pzre.bridge.NativeWorld;
import pzre.bridge.NativeActorRagdolls;
import zombie.config.BooleanConfigOption;
import zombie.network.GameClient;
import zombie.network.GameServer;

public final class Core {
    private static final Core instance = new Core();
    private final BooleanConfigOption optionUsePhysicsHitReaction = new BooleanConfigOption("usePhysicsHitReaction", true);

    private Core() {}

    public static Core getInstance() { return instance; }

    public int getScreenWidth() { return NativeViewport.width(); }
    public int getScreenHeight() { return NativeViewport.height(); }
    public boolean isDedicated() { return GameServer.server; }
    public boolean getOptionUsePhysicsHitReaction() {
        return !GameClient.client && !GameServer.server && NativeActorRagdolls.isSupported() &&
                optionUsePhysicsHitReaction.getValue();
    }
    public void setOptionUsePhysicsHitReaction(boolean value) { optionUsePhysicsHitReaction.setValue(value); }
    public boolean isNoSave() {
        String name = NativeWorld.saveName();
        return name == null || name.isEmpty();
    }
}
