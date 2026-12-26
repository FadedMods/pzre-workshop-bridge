package zombie.iso;

import se.krka.kahlua.vm.KahluaTable;
import zombie.inventory.InventoryItem;

public final class IsoMarkers {
    public static class IsoMarker {
        private int id;
        public int getID() { return id; }
        public void remove() {}
    }

    public static final IsoMarkers instance = new IsoMarkers();

    public void reset() {}
    public void update() {}
    public boolean removeIsoMarker(IsoMarker marker) { return false; }
    public boolean removeIsoMarker(int id) { return false; }
    public IsoMarker getIsoMarker(int id) { return null; }
    public IsoMarker addIsoMarker(String sprite, IsoGridSquare sq, float r, float g, float b, float a) { return new IsoMarker(); }
    public IsoMarker addIsoMarker(KahluaTable table, IsoGridSquare sq, float r, float g, float b, float a) { return new IsoMarker(); }
    public IsoMarker addIsoMarker(InventoryItem item, IsoGridSquare sq, float r, float g, float b, float a, float scale) { return new IsoMarker(); }
    public void renderIsoMarkers(IsoCell.PerPlayerRender perPlayerRender, int z, int playerIndex) {}
    public void renderIsoMarkers(int a, int b) {}
    public void render() {}
}
