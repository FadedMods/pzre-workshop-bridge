package zombie.input;

/** Bridge-provided stock surface for the PZ:RE fork (generated from stock signatures). */
public class JoypadManager {
    public JoypadManager() { }

    public static class Joypad {
        public Joypad() { }
    
        public int getID() { return 0; }
        public float getLTValue() { return 0; }
        public float getMovementAxisXRaw() { return 0; }
        public float getMovementAxisYRaw() { return 0; }
        public float getRTValue() { return 0; }
}

    public java.util.HashSet activeControllerGuids = new java.util.HashSet();
    public static zombie.input.JoypadManager instance = new JoypadManager();
    public zombie.input.JoypadManager.Joypad getFromControllerID(int p0) { return null; }
    public boolean isRBPressed(int p0) { return false; }
    public void setControllerActive(java.lang.String p0, boolean p1) {  }
}
