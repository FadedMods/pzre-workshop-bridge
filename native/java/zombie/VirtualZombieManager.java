package zombie;

import java.util.ArrayList;
import zombie.characters.IsoZombie;
import zombie.iso.IsoChunk;
import zombie.iso.IsoCell;
import zombie.iso.IsoDirections;
import zombie.iso.IsoGridSquare;
import zombie.iso.RoomDef;
import zombie.iso.areas.IsoRoom;

/** Indoor population entry points consulted by Deadflow. */
public class VirtualZombieManager {
    public static final VirtualZombieManager instance = new VirtualZombieManager();
    public final ArrayList<IsoGridSquare> choices = new ArrayList<>();

    public void roomSpotted(IsoRoom room) {}

    public void addIndoorZombiesToChunk(IsoChunk chunk, IsoRoom room, int count, ArrayList<?> zombies) {}

    public boolean removeZombieFromWorld(IsoZombie zombie) {
        var cell = IsoCell.getInstance();
        return cell != null && cell.nativeZombies().detach(zombie);
    }

    public void reuseZombie(IsoZombie zombie) {}

    public void tryAddIndoorZombies(RoomDef room, boolean force) {}

    public ArrayList<IsoZombie> addZombiesToMap(int count, RoomDef room, boolean indoors) {
        return new ArrayList<>();
    }

    public IsoZombie createRealZombieAlways(IsoDirections direction, boolean dead, int outfit, int extra) {
        var cell = IsoCell.getInstance();
        if (dead || cell == null) return null;
        for (IsoGridSquare square : choices) {
            IsoZombie zombie = cell.nativeZombies().materialize(square, direction, outfit);
            if (zombie != null) return zombie;
        }
        return null;
    }
}
