package zombie.randomizedWorld;

import java.util.ArrayList;
import zombie.characters.IsoZombie;
import zombie.iso.IsoDirections;
import zombie.iso.IsoGridSquare;
import zombie.iso.objects.IsoDeadBody;

/** Base for randomized world stories. */
public class RandomizedWorldBase {
    public ArrayList<IsoZombie> addZombiesOnSquare(int count, String outfit, Integer femaleChance, IsoGridSquare square) {
        return new ArrayList<>();
    }

    public IsoDeadBody createRandomDeadBody(float x, float y, float z, float direction, boolean skeleton,
                                             int crawler, int fall, String outfit) {
        IsoDeadBody body = new IsoDeadBody();
        body.setFakeDead(false);
        return body;
    }

    public IsoDeadBody createRandomDeadBody(IsoGridSquare square, IsoDirections direction, boolean skeleton,
                                             int crawler, int fall, String outfit, Integer femaleChance) {
        IsoDeadBody body = new IsoDeadBody(square);
        body.setFakeDead(false);
        return body;
    }
}
