package zombie.iso.areas;

/** The native town room and its owning building. */
public final class IsoRoom {
    private final String name;
    public final IsoBuilding building;

    public IsoRoom(String name, IsoBuilding building) {
        this.name = name;
        this.building = building;
    }

    public String getName() { return name; }
    public IsoBuilding getBuilding() { return building; }

    public zombie.iso.RoomDef def;
    public java.util.ArrayList getSquares() { return new java.util.ArrayList(); }
}
