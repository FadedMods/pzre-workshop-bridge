package zombie.tileDepth;

import gnu.trove.list.array.TFloatArrayList;
import org.joml.Vector3f;

/** Bridge-provided stock surface for the PZ:RE fork (generated from stock signatures). */
public class TileGeometryFile {
    public TileGeometryFile() { }

    public enum Plane {
        XY, XZ, YZ
    }

    public static class Geometry {
        public Geometry() { }
        public boolean isBox() { return false; }
        public Box asBox() { return this instanceof Box b ? b : null; }
        public boolean isCylinder() { return false; }
        public Cylinder asCylinder() { return this instanceof Cylinder c ? c : null; }
        public boolean isPolygon() { return false; }
        public Polygon asPolygon() { return this instanceof Polygon p ? p : null; }
    }

    public static class Box extends Geometry {
        public Box() { }
        public final Vector3f min = new Vector3f();
        public final Vector3f max = new Vector3f();
        public final Vector3f rotate = new Vector3f();
        public final Vector3f translate = new Vector3f();
        public boolean bExtrude;
        @Override public boolean isBox() { return true; }
    }

    public static class Cylinder extends Geometry {
        public Cylinder() { }
        public float radius1;
        public float radius2;
        public float height;
        public final Vector3f rotate = new Vector3f();
        public final Vector3f translate = new Vector3f();
        @Override public boolean isCylinder() { return true; }
    }

    public static class Polygon extends Geometry {
        public Polygon() { }
        public Plane plane = Plane.XY;
        public final Vector3f rotate = new Vector3f();
        public final Vector3f translate = new Vector3f();
        public final TFloatArrayList points = new TFloatArrayList();
        public final TFloatArrayList triangles = new TFloatArrayList();
        @Override public boolean isPolygon() { return true; }
    }
}
