package zombie.iso;

/** A room definition used when spawning indoor zombies. */
public class RoomDef {

    public static class RoomRect {
        public RoomRect() { }

        public int x;
        public int y;
        public int h;
        public int w;
        public int getX() { return x; }
        public int getX2() { return x + w; }
        public int getY() { return y; }
        public int getY2() { return y + h; }
    }

    public zombie.iso.BuildingDef building;
    public long id;
    public int level;
    public boolean lightsActive;
    public java.lang.String name;
    public java.util.ArrayList objects = new java.util.ArrayList();
    public java.util.ArrayList rects = new java.util.ArrayList();
    public int x;
    public int x2;
    public int y;
    public int y2;
    public long getID() { return 0; }
    public zombie.iso.areas.IsoRoom getIsoRoom() { return null; }
    public java.lang.String getName() { return null; }
    public int getX() { return 0; }
    public int getX2() { return 0; }
    public int getY() { return 0; }
    public int getY2() { return 0; }
    public int getZ() { return 0; }
    public boolean isEmptyOutside() { return false; }
}