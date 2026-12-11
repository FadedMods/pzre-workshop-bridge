package zombie.characters.BodyDamage;

import java.io.IOException;
import java.nio.ByteBuffer;
import java.util.ArrayList;
import java.util.Objects;
import pzre.bridge.NativeActors;
import pzre.bridge.NativeBodyDamage;
import pzre.bridge.NativeBodyDamage.Field;
import zombie.characters.ClothingWetnessSync;
import zombie.characters.IsoGameCharacter;
import zombie.characters.IsoPlayer;
import zombie.characters.IsoSurvivor;

public final class BodyDamage {
    private static final int FORMAT = 0x505a4201;
    private static final int THERMAL_END = NativeBodyDamage.THERMAL_OFFSET + NativeBodyDamage.THERMAL_SIZE;
    private static final int SAVE_SIZE = Integer.BYTES + NativeBodyDamage.SNAPSHOT_SIZE + Integer.BYTES;
    private final IsoGameCharacter owner;
    private final ClothingWetnessSync clothingWetnessSync;
    private final ArrayList<BodyPart> parts = new ArrayList<>(BodyPartType.MAX.index());
    private Thermoregulator thermoregulator;
    private byte[] loadingBody;
    private long lastIllnessFrame;

    public BodyDamage(IsoGameCharacter owner) {
        this.owner = Objects.requireNonNull(owner);
        clothingWetnessSync = owner instanceof IsoPlayer player ? new ClothingWetnessSync(player) : null;
        for (int index = 0; index < BodyPartType.MAX.index(); ++index)
            parts.add(new BodyPart(BodyPartType.FromIndex(index), owner));
    }

    public BodyPart getBodyPart(BodyPartType type) { return parts.get(BodyPartType.ToIndex(type)); }
    public ArrayList<BodyPart> getBodyParts() { return new ArrayList<>(parts); }
    public float getBodyPartHealth(BodyPartType type) { return getBodyPart(type).getHealth(); }
    public float getBodyPartHealth(int index) { return parts.get(index).getHealth(); }
    public float getHealth() { return getOverallBodyHealth(); }
    public void AddDamage(int index, float amount) { parts.get(index).ReduceHealth(amount); }
    public void AddDamage(BodyPartType type, float amount) { getBodyPart(type).ReduceHealth(amount); }
    public void AddGeneralHealth(float amount) {
        if (amount > 0f) NativeBodyDamage.adjustHealth(owner, amount);
    }

    public void ReduceGeneralHealth(float amount) {
        if (amount > 0f) NativeBodyDamage.adjustHealth(owner, -amount);
    }
    public void calculateOverallHealth() { NativeBodyDamage.adjustHealth(owner, 0f); }
    public void Update() { calculateOverallHealth(); }

    public void UpdateWetness() {
        if (clothingWetnessSync != null) clothingWetnessSync.update();
        else owner.getClothingWetness().calculateExposedItems();
    }

    public void UpdateCold() { UpdateIllness(); }

    private void UpdateIllness() {
        if (!(owner instanceof IsoSurvivor survivor) || survivor.isDead()) return;
        long frame = NativeActors.simulationFrame();
        if (frame == 0 || frame == lastIllnessFrame) return;
        NativeBodyDamage.updateIllness(survivor);
        lastIllnessFrame = frame;
    }
    public float getOverallBodyHealth() { return NativeBodyDamage.value(owner, -1, Field.OVERALL_HEALTH); }
    public float getInfectionLevel() { return NativeBodyDamage.value(owner, -1, Field.INFECTION_LEVEL); }
    public float getFoodSicknessLevel() { return NativeBodyDamage.value(owner, -1, Field.FOOD_SICKNESS); }
    public float getHealthFromFoodTimer() { return NativeBodyDamage.value(owner, -1, Field.HEALTH_FROM_FOOD_TIMER); }
    public float getWetness() { return NativeBodyDamage.value(owner, -1, Field.WETNESS); }
    public float getCatchACold() { return NativeBodyDamage.value(owner, -1, Field.CATCH_COLD); }
    public boolean isHasACold() { return NativeBodyDamage.value(owner, -1, Field.HAS_COLD) != 0; }
    public float getColdStrength() { return NativeBodyDamage.value(owner, -1, Field.COLD_STRENGTH); }
    public float getColdReduction() { return NativeBodyDamage.value(owner, -1, Field.COLD_REDUCTION); }
    public float getColdDamageStage() { return getThermoregulator().getThermalDamage(); }
    public Thermoregulator getThermoregulator() {
        if (thermoregulator == null) thermoregulator = new Thermoregulator(this);
        return thermoregulator;
    }
    public IsoGameCharacter getParentChar() { return owner; }
    public boolean IsInfected() { return NativeBodyDamage.value(owner, -1, Field.BODY_INFECTED) != 0; }
    public boolean IsInfected(BodyPartType type) { return getBodyPart(type).IsInfected(); }
    public boolean IsInfected(int index) { return parts.get(index).IsInfected(); }
    public boolean isInfected() { return IsInfected(); }
    public boolean isInf() { return IsInfected(); }

    public void save(ByteBuffer buffer) throws IOException {
        if (buffer.remaining() < SAVE_SIZE || buffer.isReadOnly())
            throw new IOException("Insufficient writable space for the body snapshot");
        byte[] state = NativeBodyDamage.capture(owner, false);
        ByteBuffer output = buffer.duplicate().order(buffer.order());
        output.putInt(FORMAT).put(state, 0, NativeBodyDamage.THERMAL_OFFSET);
        Thermoregulator.writeState(output, state, NativeBodyDamage.THERMAL_OFFSET);
        output.put(state, THERMAL_END, state.length - THERMAL_END);
        buffer.position(output.position());
    }

    public void load(ByteBuffer buffer, int worldVersion) throws IOException {
        if (loadingBody != null) throw new IOException("A body snapshot is already being read");
        ByteBuffer input = buffer.duplicate().order(buffer.order());
        if (input.remaining() < SAVE_SIZE || input.getInt() != FORMAT)
            throw new IOException("Unsupported native body snapshot format");

        byte[] state = new byte[NativeBodyDamage.SNAPSHOT_SIZE];
        input.get(state, 0, NativeBodyDamage.THERMAL_OFFSET);
        Thermoregulator loaded = thermoregulator;
        loadingBody = state;
        try {
            if (loaded != null) {
                loaded.load(input, worldVersion);
            } else {
                loaded = new Thermoregulator(this);
                loaded.load(input, worldVersion);
            }
            if (input.position() != buffer.position() + Integer.BYTES * 2 + THERMAL_END)
                throw new IOException("The thermal snapshot did not consume its record");
            input.get(state, THERMAL_END, state.length - THERMAL_END);
            NativeBodyDamage.restore(owner, state, false);
        } finally {
            loadingBody = null;
        }
        thermoregulator = loaded;
        buffer.position(input.position());
    }

    void restoreThermalState(byte[] state) throws IOException {
        if (loadingBody == null)
            NativeBodyDamage.restore(owner, state, true);
        else
            System.arraycopy(state, 0, loadingBody, NativeBodyDamage.THERMAL_OFFSET, state.length);
    }

    public void SetBandaged(int index, boolean enabled, float life, boolean alcoholic, String fullType) {
        parts.get(index).setBandaged(enabled, life, alcoholic, fullType);
    }
}
