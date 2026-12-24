package zombie.iso;

/** Bridge-provided stock per-player camera for the PZ:RE fork. */
public final class PlayerCamera {
    private float rightClickXf;
    private float rightClickYf;
    public final int playerIndex;
    public float offX;
    public float offY;
    public float rightClickTargetX;
    public float rightClickTargetY;
    public float rightClickX;
    public float rightClickY;

    public PlayerCamera(int playerIndex) {
        this.playerIndex = playerIndex;
    }

    public int getPlayerIndex() { return playerIndex; }
    public float getOffX() { return offX; }
    public float getOffY() { return offY; }

    public void update() {  }
}
