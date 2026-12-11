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
}
