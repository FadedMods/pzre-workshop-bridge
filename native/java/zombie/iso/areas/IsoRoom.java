package zombie.iso.areas;

/** The native town room and its owning building. */
public final class IsoRoom {
    private final String name;
    private final IsoBuilding building;

    public IsoRoom(String name, IsoBuilding building) {
        this.name = name;
        this.building = building;
    }

    public String getName() { return name; }
    public IsoBuilding getBuilding() { return building; }
}
