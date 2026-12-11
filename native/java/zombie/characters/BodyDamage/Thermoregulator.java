package zombie.characters.BodyDamage;

import java.io.IOException;
import java.nio.ByteBuffer;
import java.util.Arrays;
import pzre.bridge.NativeActors;
import pzre.bridge.NativeBodyDamage;
import pzre.bridge.NativeBodyDamage.NodeField;
import pzre.bridge.NativeBodyDamage.RegulatorField;
import zombie.characterTextures.BloodBodyPartType;
import zombie.characters.IsoGameCharacter;
import zombie.characters.IsoPlayer;
import zombie.characters.IsoSurvivor;
import zombie.scripting.objects.MoodleType;

public final class Thermoregulator {
    private static final int FORMAT = 0x505a5401;
    private static final float MAX_METABOLIC_TARGET = 10.3f;
    private static final boolean TRANSFERRED_OWNER = Arrays.stream(Thermoregulator.class.getInterfaces()).anyMatch(type ->
            type.getName().equals("com.fadedmods.echoesofhumanity.integration.EchoesOfHumanityNativeThermalGraph"));
    private final BodyDamage body;
    private final IsoGameCharacter character;
    private final IsoPlayer player;
    private final ThermalNode[] nodes = new ThermalNode[BodyPartType.MAX.index()];
    private long lastNativeFrame;
    private float requestedTarget = Float.NaN;
    private float requestedMovementScale = Float.NaN;
    private double requestedMass = Double.NaN;

    public Thermoregulator(BodyDamage body) {
        this.body = body;
        character = body.getParentChar();
        player = character instanceof IsoPlayer localPlayer ? localPlayer : null;
        for (int index = 0; index < nodes.length; ++index)
            nodes[index] = new ThermalNode(index);
    }

    public int getNodeSize() { return nodes.length; }
    public ThermalNode getNode(int index) { return index >= 0 && index < nodes.length ? nodes[index] : null; }
    public ThermalNode getNodeForType(BodyPartType type) { return type == null ? null : getNode(type.index()); }
    public ThermalNode getNodeForBloodType(BloodBodyPartType type) { return type == null ? null : getNode(type.index()); }

    private float read(RegulatorField field) { return NativeBodyDamage.thermal(character, field, false); }
    public float getCoreTemperature() { return read(RegulatorField.CORE_TEMPERATURE); }
    public float getCoreCelcius() { return getCoreTemperature(); }
    public float getCoreTemperatureUI() { return NativeBodyDamage.thermal(character, RegulatorField.CORE_TEMPERATURE, true); }
    public float getSetPoint() { return read(RegulatorField.SET_POINT); }
    public float getMetabolicRate() { return read(RegulatorField.METABOLIC_RATE); }
    public float getMetabolicTarget() { return read(RegulatorField.METABOLIC_TARGET); }
    public float getMetabolicRateReal() { return read(RegulatorField.METABOLIC_RATE_REAL); }
    public float getHeatGeneration() { return getMetabolicRateReal(); }
    public float getHeatGenerationUI() { return NativeBodyDamage.thermal(character, RegulatorField.METABOLIC_RATE_REAL, true); }
    public float getExternalAirTemperature() { return read(RegulatorField.AIR); }
    public float getTemperatureAir() { return getExternalAirTemperature(); }
    public float getTemperatureAirAndWind() { return read(RegulatorField.AIR_AND_WIND); }
    public float getCoreHeatDelta() { return read(RegulatorField.CORE_HEAT_DELTA); }
    public float getCoreRateOfChange() { return read(RegulatorField.CORE_RATE); }
    public float getBodyHeatDelta() { return read(RegulatorField.BODY_HEAT_DELTA); }
    public float getThermalDamage() { return read(RegulatorField.THERMAL_DAMAGE); }

    public float getCatchAColdDelta() {
        if ((player != null || usesTransferredOwner()) && player.getMoodles().isMaxMoodleLevel(MoodleType.DEAD)) return 0f;
        return character.isDead() ? 0f : NativeBodyDamage.coldRisk(character);
    }

    public void update() {
        if (!(character instanceof IsoSurvivor survivor) || survivor.isDead()) return;
        long frame = NativeActors.simulationFrame();
        if (frame == 0 || frame == lastNativeFrame) return;
        boolean transferredOwner = usesTransferredOwner();
        try {
            if (transferredOwner) {
                updateMetabolicRate();
                updateNodesHeatDelta();
            }
            NativeBodyDamage.updateThermal(survivor, requestedTarget, requestedMass, requestedMovementScale);
            lastNativeFrame = frame;
            if (transferredOwner) updateThermalDamage(getCoreHeatDelta());
        } finally {
            requestedTarget = Float.NaN;
            requestedMass = Double.NaN;
            requestedMovementScale = Float.NaN;
        }
    }

    private boolean usesTransferredOwner() {
        return TRANSFERRED_OWNER && character instanceof IsoSurvivor survivor && survivor.hasModData() &&
                survivor.getModData().rawget("EchoesOfHumanity.Npc.InstanceId") instanceof String id && !id.isBlank();
    }

    public void setMetabolicTarget(float value) {
        if (!Float.isFinite(value) || value < 0f) return;
        float target = Math.min(value, MAX_METABOLIC_TARGET);
        requestedTarget = Float.isNaN(requestedTarget) ? target : Math.max(requestedTarget, target);
    }

    private void updateMetabolicRate() {
        setMetabolicTarget(getMetabolicTarget());
        var carried = player.getInventory();
        int capacity = player.getMaxWeight();
        if (carried != null && capacity > 0) {
            float ratio = Math.max(0f, Math.min(1f, carried.getCapacityWeight() / capacity));
            setMetabolicTarget(requestedTarget * (1f + 0.35f * ratio * ratio));
        }
        var moodles = player.getMoodles();
        requestedMovementScale = moodles.getMoodleLevel(MoodleType.HYPOTHERMIA) > 0 ? getMovementModifier() : 1f;
    }

    private void updateNodesHeatDelta() {
        Nutrition nutrition = player.getNutrition();
        requestedMass = nutrition.getWeight();
    }

    private void updateThermalDamage(float heatDelta) {
        if (player.getMoodles().getMoodleLevel(MoodleType.HYPOTHERMIA) < 4 || heatDelta >= 0f) return;
        BodyDamage damage = player.getBodyDamage();
        float coldDamage = damage.getColdDamageStage();
        if (!Float.isFinite(coldDamage) || coldDamage <= 0f) return;
        float ceiling = Math.max(0f, 100f * (1f - coldDamage));
        damage.calculateOverallHealth();
        if (damage.getOverallBodyHealth() > ceiling)
            damage.ReduceGeneralHealth(damage.getOverallBodyHealth() - ceiling);
    }

    static void writeState(ByteBuffer buffer, byte[] state, int start) {
        buffer.putInt(FORMAT).put(state, start, NativeBodyDamage.THERMAL_SIZE);
    }

    public void save(ByteBuffer buffer) throws IOException {
        if (buffer.remaining() < Integer.BYTES + NativeBodyDamage.THERMAL_SIZE || buffer.isReadOnly())
            throw new IOException("Insufficient writable space for the thermal snapshot");
        writeState(buffer, NativeBodyDamage.capture(character, true), 0);
    }

    public void load(ByteBuffer buffer, int worldVersion) throws IOException {
        ByteBuffer input = buffer.duplicate().order(buffer.order());
        if (input.remaining() < Integer.BYTES + NativeBodyDamage.THERMAL_SIZE || input.getInt() != FORMAT)
            throw new IOException("Unsupported native thermal snapshot format");
        byte[] state = new byte[NativeBodyDamage.THERMAL_SIZE];
        input.get(state);
        body.restoreThermalState(state);
        buffer.position(input.position());
    }

    public float getMovementModifier() { return thermalModifier(0f); }
    public float getCombatModifier() { return thermalModifier(0.1f); }

    private float thermalModifier(float severe) {
        if (!(character instanceof IsoPlayer player)) return 1f;
        var moodles = player.getMoodles();
        int heat = moodles.getMoodleLevel(MoodleType.HYPERTHERMIA);
        int level = heat >= 2 ? heat : moodles.getMoodleLevel(MoodleType.HYPOTHERMIA);
        return switch (level) {
            case 2 -> 0.66f;
            case 3 -> 0.33f;
            case 4 -> severe;
            default -> 1f;
        };
    }

    public final class ThermalNode {
        private final int part;
        private ThermalNode(int part) { this.part = part; }
        private float read(NodeField field, boolean ui) { return NativeBodyDamage.thermal(character, part, field, ui); }

        public float getCelcius() { return read(NodeField.TEMPERATURE, false); }
        public float getSkinCelcius() { return read(NodeField.SKIN_TEMPERATURE, false); }
        public float getSkinCelciusUI() { return read(NodeField.SKIN_TEMPERATURE, true); }
        public float getHeatDelta() { return read(NodeField.HEAT_DELTA, false); }
        public float getHeatDeltaUI() { return read(NodeField.HEAT_DELTA, true); }
        public float getPrimaryDelta() { return read(NodeField.PRIMARY_DELTA, false); }
        public float getPrimaryDeltaUI() { return read(NodeField.PRIMARY_DELTA, true); }
        public float getSecondaryDelta() { return read(NodeField.SECONDARY_DELTA, false); }
        public float getSecondaryDeltaUI() { return read(NodeField.SECONDARY_DELTA, true); }
        public float getInsulation() { return read(NodeField.INSULATION, false); }
        public float getInsulationUI() { return read(NodeField.INSULATION, true); }
        public float getWindresist() { return read(NodeField.WIND_RESISTANCE, false); }
        public float getWindresistUI() { return read(NodeField.WIND_RESISTANCE, true); }
        public float getClothingWetness() { return read(NodeField.CLOTHING_WETNESS, false); }
        public float getClothingWetnessUI() { return read(NodeField.CLOTHING_WETNESS, true); }
        public float getBodyWetness() { return read(NodeField.BODY_WETNESS, false); }
        public float getBodyWetnessUI() { return read(NodeField.BODY_WETNESS, true); }
        public float getBodyResponse() { return read(NodeField.BODY_RESPONSE, false); }
        public float getBodyResponseUI() { return read(NodeField.BODY_RESPONSE, true); }
    }
}
