package zombie.characters;

import java.util.ArrayList;
import java.util.Arrays;
import pzre.bridge.NativeActors;
import pzre.bridge.NativeTraversal;
import zombie.WorldSoundManager;
import zombie.characters.BodyDamage.Nutrition;
import zombie.core.opengl.Shader;
import zombie.core.skinnedmodel.advancedanimation.AdvancedAnimator;
import zombie.core.textures.ColorInfo;

public class IsoPlayer extends IsoGameCharacter {
    public static volatile int numPlayers;
    public static final IsoPlayer[] players = new IsoPlayer[4];
    private static final Role playerRole = new Role("player");
    static { playerRole.setReadOnly(); }
    private final Nutrition nutrition = new Nutrition(this);
    private boolean renderAccepted;
    public static IsoPlayer getInstance() { return NativeActors.playerInstance(); }
    public static int getPlayerIndex() { return getInstance() == null ? -1 : 0; }
    public int getIndex() { return isLocalPlayer() ? 0 : -1; }
    public final int getPlayerNum() { return getIndex(); }
    public boolean isLocalPlayer() { return this == getInstance(); }
    public AdvancedAnimator getAdvancedAnimator() { return isAnimal() ? null : AdvancedAnimator.playerGraph(); }
    public NetworkPlayerAI getNetworkCharacterAI() { return null; }
    public short getOnlineID() { return NativeActors.playerOnlineId(this); }
    public String getUsername() { return NativeActors.playerName(this); }
    public Role getRole() { return playerRole; }
    public boolean isSeeEveryone() { return getRole().hasCapability(Capability.SeesInvisiblePlayers); }
    public boolean isGhostMode() { return NativeActors.playerGhost(this); }
    public boolean isSolidForSeparate() { return !isGhostMode() && !isDead(); }

    public void addWorldSoundUnlessInvisible(int radius, int volume, boolean stressHumans) {
        var square = getCurrentSquare();
        if (!isGhostMode() && square != null && radius > 0 && volume >= 0)
            WorldSoundManager.instance.addSound(this, square.getX(), square.getY(), square.getZ(),
                    radius, volume, stressHumans);
    }

    public void render(float x, float y, float z, ColorInfo color, boolean attachments, boolean shadows, Shader shader) {
        renderAccepted = true;
    }

    public void renderlast() { renderAccepted = true; }

    public boolean acceptsNativeRender(boolean latePass) {
        renderAccepted = false;
        if (latePass) renderlast();
        else render(getX(), getY(), getZ(), new ColorInfo(), true, true, null);
        return renderAccepted;
    }
    public boolean isAttackStarted() { return hasActorStatus(NativeTraversal.ATTACK_STARTED); }
    public boolean isBlockMovement() { return hasActorStatus(NativeTraversal.BLOCK_MOVEMENT); }
    public static final class InputState {}
    public boolean updateInternal2() {
        isBlockMovement();
        return false;
    }
    public void UpdateInputState(InputState state) {}
    public Nutrition getNutrition() { return nutrition; }

    public static ArrayList<IsoPlayer> getPlayers() {
        return new ArrayList<>(Arrays.asList(players));
    }

    public static final class MoveVars {
        public float moveX;
        public float moveY;
        public float strafeX;
        public float strafeY;
        public zombie.iso.IsoDirections newFacing;
        public MoveVars() { }
    }

    public zombie.iso.Vector2 getDeferredMovement(zombie.iso.Vector2 p0, boolean p1) { return null; }
    public void updateMovementFromInput(zombie.characters.IsoPlayer.MoveVars p0) {  }
    public zombie.iso.Vector2 getInputMoveVector(zombie.iso.Vector2 p0) { return null; }
    public void setAngleFromAim() {  }
    public void updateLOS() {  }
    public zombie.characters.CharacterInputMode getInputMode() { return zombie.characters.CharacterInputMode.KEYBOARD; }
    public boolean isJoypadButtonsActive() { return false; }

    public short onlineId;
    public java.util.Stack getLastSpotted() { return null; }
    public boolean CanSee(zombie.iso.IsoMovingObject p0) { return true; }
    public int getJoypadBind() { return -1; }
    public boolean isAttackButtonDown() { return false; }
    public boolean isBuildCheat() { return false; }
    public boolean isDraggingCorpse() { return false; }
    public boolean isJoypadIgnoreAimUntilCentered() { return false; }
    public boolean isKnownPoison(zombie.inventory.InventoryItem p0) { return false; }
    public boolean isLookingWhileInVehicle() { return false; }
    public boolean isPlayerMoving() { return false; }
    public boolean isRecipeActuallyKnown(java.lang.String p0) { return false; }
    public boolean isSitOnGround() { return false; }
    public boolean isSittingOnFurniture() { return false; }
    public boolean isTurningAround() { return false; }
    public boolean isWearingNightVisionGoggles() { return false; }
    public void setForwardDirection(float p0, float p1) {  }
    public static void setInstance(zombie.characters.IsoPlayer p0) {  }
    public void setLastSpotted(java.util.Stack p0) {  }
    public void setTargetAndCurrentDirection(float p0, float p1) {  }
    public void setTargetVerticalAimAngle(float p0) {  }
}
