package zombie.randomizedWorld.randomizedBuilding;

import java.util.ArrayList;
import zombie.characters.IsoZombie;
import zombie.iso.BuildingDef;
import zombie.iso.IsoGridSquare;
import zombie.iso.RoomDef;
import zombie.iso.areas.IsoBuilding;

/** Building story callback field-operations mods inject. */
public class RandomizedBuildingBase {
    public void ChunkLoaded(IsoBuilding building) {}

    public ArrayList<IsoZombie> addZombiesOnSquare(int count, String outfit, Integer femaleChance, IsoGridSquare square) {
        return new ArrayList<>();
    }

    public ArrayList<IsoZombie> addZombies(BuildingDef building, int count, String outfit, Integer femaleChance, RoomDef room) {
        return new ArrayList<>();
    }
}
