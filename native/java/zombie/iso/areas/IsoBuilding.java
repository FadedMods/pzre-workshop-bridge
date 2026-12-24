package zombie.iso.areas;

/** Identity of a building in the active fork town. */
public final class IsoBuilding {
    private final int id;

    public IsoBuilding(int id) {
        this.id = id;
    }

    public int getID() { return id; }

    public zombie.iso.BuildingDef def = new zombie.iso.BuildingDef();
    public java.util.Vector rooms = new java.util.Vector();
    public zombie.iso.BuildingDef getDef() { return def; }
}
