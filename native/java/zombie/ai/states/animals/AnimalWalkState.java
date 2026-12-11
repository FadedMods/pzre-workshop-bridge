package zombie.ai.states.animals;

import zombie.ai.State;
import zombie.characters.IsoGameCharacter;
import zombie.characters.animals.IsoAnimal;

/** The walking state for animals stepped by the bridge world simulation. */
public final class AnimalWalkState extends State {
    private static final AnimalWalkState INSTANCE = new AnimalWalkState();

    private AnimalWalkState() { super(false, false, false, false); }

    public static AnimalWalkState instance() { return INSTANCE; }

    @Override public void execute(IsoGameCharacter actor) {
        ((IsoAnimal) actor).advanceNativeWalk();
    }

    public boolean isMoving(IsoGameCharacter actor) {
        return actor instanceof IsoAnimal animal && animal.isMoving();
    }
}
