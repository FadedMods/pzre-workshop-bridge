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

    public static boolean soundDisabled;
    public static boolean debug;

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

    // Stock volume options (0-10) the game's sound takeover reads at startup.
    public int getOptionSoundVolume() { return 8; }
    public int getOptionMusicVolume() { return 8; }
    public int getOptionAmbientVolume() { return 8; }
    public int getOptionVehicleEngineVolume() { return 8; }

    public void EndFrame(int p0) {  }
    public void EndFrame() {  }
    public boolean loadOptions() { return false; }
    public void saveOptions() {  }
    public void DoFrameReady() {  }
    public static boolean isImGui() { return false; }
    public boolean getPerfReflectionsOnLoad() { return false; }

    public static class KeyBinding {
        public KeyBinding() { }
    
        public int altKey() { return 0; }
        public int keyValue() { return 0; }
}

    public static zombie.ui.UITextEntryInterface currentTextEntryBox;
    public static boolean safeMode;
    public float uiRenderAccumulator;
    public zombie.core.textures.ColorInfo getBadHighlitedColor() { return null; }
    public zombie.core.GameMode getGameMode() { return zombie.core.GameMode.SANDBOX; }
    public zombie.core.GameVersion getGameVersion() { return null; }
    public zombie.core.textures.ColorInfo getGoodHighlitedColor() { return null; }
    public zombie.core.textures.TextureFBO getOffscreenBuffer() { return null; }
    public int getOptionActionProgressBarSize() { return 0; }
    public int getOptionBloodDecals() { return 0; }
    public java.lang.String getOptionControllerButtonStyleString() { return "Xbox"; }
    public boolean getOptionDisableLightningDuringStorms() { return false; }
    public boolean getOptionLockCursorToWindow() { return false; }
    public int getOptionMaxCrosshairOffset() { return 0; }
    public boolean getOptionPanCameraWhileDriving() { return false; }
    public int getOptionReticleMode() { return 0; }
    public boolean getOptionShowAimTexture() { return false; }
    public boolean getOptionShowReticleTexture() { return false; }
    public boolean getOptionShowValidTargetReticleTexture() { return false; }
    public boolean getOptionUIFBO() { return false; }
    public int getOptionUIRenderFPS() { return 0; }
    public boolean getUseOpenGL21() { return false; }
    public java.lang.String getVersion() { return null; }
    public float getZoom(int p0) { return 0; }
    public boolean isKey(zombie.input.KeybindId p0, java.lang.Integer p1) { return false; }
    public boolean isOption3DGroundItem() { return false; }
    public boolean isOptionSimpleClothingTextures(boolean p0) { return false; }
    public boolean isToggleToSprint() { return false; }
    public boolean isTutorial() { return false; }
    public static boolean isUseGameViewport() { return false; }
    public void quitToDesktop() {  }
    public void setLastRenderedFBO(zombie.core.textures.TextureFBO p0) {  }
    public void setOptionShowAimTexture(boolean p0) {  }
    public void setOptionShowReticleTexture(boolean p0) {  }
    public void setOptionShowValidTargetReticleTexture(boolean p0) {  }
    public void setOptionTextureCompression(boolean p0) {  }
    public boolean supportsFBO() { return false; }
}
