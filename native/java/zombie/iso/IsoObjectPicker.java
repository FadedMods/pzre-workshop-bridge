package zombie.iso;

/** Bridge-provided stock picked-object record for the PZ:RE fork. */
public final class IsoObjectPicker {
    /** Stock clicked-object record. */
    public static class ClickObject {
        public IsoObject object;
        public int x;
        public int y;
        public int z;

        public ClickObject() {
        }

        public ClickObject(IsoObject object, int x, int y, int z) {
            this.object = object;
            this.x = x;
            this.y = y;
            this.z = z;
        }
    
        public boolean flip;
        public int height;
        public int lx;
        public int ly;
        public float scaleX;
        public float scaleY;
        public int score;
        public zombie.iso.IsoGridSquare square;
        public zombie.iso.IsoObject tile;
        public int width;
}

    private IsoObjectPicker() {
    }

    public zombie.iso.IsoObjectPicker.ClickObject ContextPick(int p0, int p1) { return null; }
    public zombie.iso.IsoObject PickDoor(int p0, int p1, boolean p2) { return null; }
    public zombie.iso.IsoObject PickWindow(int p0, int p1) { return null; }
    public zombie.iso.IsoObject PickWindowFrame(int p0, int p1) { return null; }
    public zombie.iso.IsoObject PickThumpable(int p0, int p1) { return null; }
    public zombie.iso.IsoObject PickHoppable(int p0, int p1) { return null; }
    public zombie.iso.IsoObject PickCorpse(int p0, int p1) { return null; }
    public zombie.iso.IsoObject PickTree(int p0, int p1) { return null; }
    public zombie.vehicles.BaseVehicle PickVehicle(int p0, int p1) { return null; }
}
