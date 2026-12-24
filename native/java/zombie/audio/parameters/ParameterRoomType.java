package zombie.audio.parameters;

/** Bridge-provided stock surface for the PZ:RE fork (generated from stock signatures). */
public class ParameterRoomType extends zombie.audio.FMODGlobalParameter {
    static zombie.audio.parameters.ParameterRoomType instance;
    static zombie.audio.parameters.ParameterRoomType.RoomType roomType;
    public ParameterRoomType() { super(null); }
    public float calculateCurrentValue() { return 0; }
    public static void setRoomType(int p0) {  }
    public static void render(zombie.characters.IsoPlayer p0) {  }
    public void setCurrentValue(float p0) {  }
    public void startEventInstance(long p0) {  }
    public void stopEventInstance(long p0) {  }
    public enum RoomType {
        Generic, Barn, Mall, Warehouse, Prison, Church, Office, Factory, MovieTheater, Basement, Bunker, House, Commercial;
    }
}
