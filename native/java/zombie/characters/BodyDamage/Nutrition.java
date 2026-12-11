package zombie.characters.BodyDamage;

import java.util.Objects;
import pzre.bridge.NativeActors;
import pzre.bridge.NativeCharacterVitals;
import pzre.bridge.NativeCharacterVitals.NutritionField;
import zombie.characters.IsoPlayer;

public final class Nutrition {
    private final IsoPlayer player;

    public Nutrition(IsoPlayer player) { this.player = Objects.requireNonNull(player); }

    private double read(NutritionField field) {
        double value = NativeCharacterVitals.readNutrition(NativeActors.stateFor(player).world(), field.ordinal());
        if (!Double.isFinite(value)) throw new IllegalStateException("Nutrition is unavailable for this player frame");
        return value;
    }

    private void write(NutritionField field, double value) {
        if (!NativeCharacterVitals.writeNutrition(NativeActors.stateFor(player).world(), field.ordinal(), value))
            throw new IllegalStateException("The fork cannot change nutrition for this player frame");
    }

    public float getCalories() { return (float) read(NutritionField.CALORIES); }
    public void setCalories(float value) { write(NutritionField.CALORIES, value); }
    public float getCarbohydrates() { return (float) read(NutritionField.CARBOHYDRATES); }
    public void setCarbohydrates(float value) { write(NutritionField.CARBOHYDRATES, value); }
    public float getProteins() { return (float) read(NutritionField.PROTEINS); }
    public void setProteins(float value) { write(NutritionField.PROTEINS, value); }
    public float getLipids() { return (float) read(NutritionField.LIPIDS); }
    public void setLipids(float value) { write(NutritionField.LIPIDS, value); }
    public double getWeight() { return read(NutritionField.WEIGHT); }
    public void setWeight(double value) { write(NutritionField.WEIGHT, value); }
    public boolean isIncWeight() { return read(NutritionField.GAIN) != 0.0; }
    public void setIncWeight(boolean value) { write(NutritionField.GAIN, value ? 1.0 : 0.0); }
    public boolean isIncWeightLot() { return read(NutritionField.GAIN_LOT) != 0.0; }
    public void setIncWeightLot(boolean value) { write(NutritionField.GAIN_LOT, value ? 1.0 : 0.0); }
    public boolean isDecWeight() { return read(NutritionField.LOSS) != 0.0; }
    public void setDecWeight(boolean value) { write(NutritionField.LOSS, value ? 1.0 : 0.0); }
}
