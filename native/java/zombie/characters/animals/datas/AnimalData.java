package zombie.characters.animals.datas;

import zombie.characters.animals.IsoAnimal;

/** Animal needs and size consulted by companion mods. */
public class AnimalData {
    public final IsoAnimal parent;
    public final AnimalGrowStage currentStage;

    public AnimalData(IsoAnimal parent, AnimalGrowStage currentStage) {
        this.parent = parent;
        this.currentStage = currentStage;
    }

    public void update() {}

    public void updateHungerAndThirst(boolean remote) {}

    public void updateHealth() {}

    public float getSize() { return parent.getAnimalSize(); }

    public float getWeight() { return parent.getAnimalWeight(); }
}
