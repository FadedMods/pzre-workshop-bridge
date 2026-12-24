package zombie.iso;

import pzre.bridge.NativeViewport;
import zombie.characters.IsoGameCharacter;
import zombie.characters.IsoPlayer;
import zombie.core.Core;
import zombie.iso.areas.IsoRoom;

/** The camera character and position for the current native render frame. */
public class IsoCamera {
    public static final FrameState frameState = new FrameState();

    public static int getScreenLeft(int player) { return NativeViewport.left(player); }
    public static int getScreenTop(int player) { return NativeViewport.top(player); }
    public static int getScreenWidth(int player) { return Core.getInstance().getScreenWidth(); }
    public static int getScreenHeight(int player) { return Core.getInstance().getScreenHeight(); }
    public static IsoGameCharacter getCameraCharacter() { return frameState.camCharacter; }
    public static float getCameraCharacterZ() { return frameState.camCharacterZ; }

    public static final class FrameState {
        public int playerIndex;
        public IsoGameCharacter camCharacter;
        public float camCharacterX;
        public float camCharacterY;
        public float camCharacterZ;
        public IsoGridSquare camCharacterSquare;
        public IsoRoom camCharacterRoom;
        public int offscreenWidth;
        public int offscreenHeight;

        public void set(int player) {
            playerIndex = player;
            camCharacter = IsoPlayer.players[player];
            camCharacterX = camCharacter == null ? 0 : camCharacter.getX();
            camCharacterY = camCharacter == null ? 0 : camCharacter.getY();
            camCharacterZ = camCharacter == null ? 0 : camCharacter.getZ();
            camCharacterSquare = camCharacter == null ? null : camCharacter.getCurrentSquare();
            camCharacterRoom = camCharacterSquare == null ? null : camCharacterSquare.getRoom();
            offscreenWidth = getScreenWidth(player);
            offscreenHeight = getScreenHeight(player);
        }
    
        public float offX;
        public float offY;
}

    public static float getOffX(int p0) { return 0; }
    public static float getOffY(int p0) { return 0; }
    public static boolean setCameraCharacter(zombie.characters.IsoGameCharacter p0) { return false; }
}
