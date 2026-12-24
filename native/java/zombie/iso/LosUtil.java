package zombie.iso;

/** Bridge-provided stock surface for the PZ:RE fork (generated from stock signatures). */
public class LosUtil {
    public LosUtil() { }
    public static zombie.iso.LosUtil.TestResults lineClear(zombie.iso.IsoCell p0, int p1, int p2, int p3, int p4, int p5, int p6, boolean p7) { return TestResults.Clear; }
    public static class PerPlayerData {
        public PerPlayerData() { }
    }
    public enum TestResults {
        Clear, ClearThroughOpenDoor, ClearThroughWindow, Blocked, ClearThroughClosedDoor;
    }
}
