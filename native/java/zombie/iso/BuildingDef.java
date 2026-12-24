package zombie.iso;

/** Building bounds used by randomized building stories. */
public class BuildingDef {

    public zombie.iso.IsoGridSquare getFreeSquareInRoom() { return null; }

    public java.util.ArrayList rooms = new java.util.ArrayList();
    public int x;
    public int x2;
    public int y;
    public int y2;
    public long getID() { return 0; }
    public java.util.ArrayList getRooms() { return rooms; }
    public int getX() { return 0; }
    public int getX2() { return 0; }
    public int getY() { return 0; }
    public int getY2() { return 0; }
}
