package zombie.iso;

/** One map cell in the active world's density grid. */
public final class IsoMetaCell {
    public final LotHeader info;

    IsoMetaCell(LotHeader info) { this.info = info; }

    public java.util.ArrayList roomList;
    public int getX() { return 0; }
    public int getY() { return 0; }
}
