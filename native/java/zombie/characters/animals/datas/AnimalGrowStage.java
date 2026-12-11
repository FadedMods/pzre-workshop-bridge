package zombie.characters.animals.datas;

/** The current species stage loaded by the native animal registry. */
public final class AnimalGrowStage {
    public final String stage;
    public final int ageToGrow;

    public AnimalGrowStage(String stage, int ageToGrow) {
        this.stage = stage;
        this.ageToGrow = ageToGrow;
    }
}
