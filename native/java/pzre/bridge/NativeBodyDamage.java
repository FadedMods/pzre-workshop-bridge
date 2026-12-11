package pzre.bridge;

import java.io.IOException;
import zombie.characters.IsoGameCharacter;
import zombie.characters.IsoSurvivor;

/** Reads and updates native player and survivor body records. */
public final class NativeBodyDamage {
    public static final int SNAPSHOT_SIZE = 0xac0;
    public static final int THERMAL_OFFSET = 0x790;
    public static final int THERMAL_SIZE = 0x314;

    private NativeBodyDamage() {}

    private record Target(long world, long id) {}

    private static Target target(IsoGameCharacter owner) {
        if (owner instanceof IsoSurvivor survivor) {
            NativeSurvivors.Actor actor = survivor.nativeActor();
            if (actor == null) throw new IllegalStateException("Survivor body is outside the native world");
            return new Target(actor.world(), actor.id());
        }
        return new Target(NativeActors.stateFor(owner).world(), 0);
    }

    // Selector order matches BodyField in lua_body_damage.cpp.
    public enum Field {
        PART_HEALTH, SCRATCH_TIME, CUT_TIME, BITE_TIME, BLEEDING_TIME, BANDAGE_LIFE, ALCOHOL_LEVEL,
        DEEP_WOUND_TIME, STITCH_TIME, FRACTURE_TIME, SPLINT_FACTOR, ADDITIONAL_PAIN, WOUND_INFECTION_LEVEL,
        BURN_TIME, LAST_BURN_WASH, STIFFNESS, PLANTAIN, COMFREY, GARLIC, PART_PAIN, ADDITIONAL_PAIN_WITH_STIFFNESS,
        SCRATCHED, CUT, BITTEN, BLEEDING, BANDAGED, INFECTED_WOUND, PART_INFECTED, GLASS, DEEP_WOUNDED,
        STITCHED, SPLINT, BURNT, NEED_BURN_WASH, HAS_INJURY, DIRTY_BANDAGE,
        OVERALL_HEALTH, INFECTION_LEVEL, BODY_INFECTED, FOOD_SICKNESS, HEALTH_FROM_FOOD_TIMER, WETNESS,
        CATCH_COLD, HAS_COLD, COLD_STRENGTH, COLD_REDUCTION
    }
    public enum RegulatorField {
        CORE_TEMPERATURE, SET_POINT, METABOLIC_RATE, METABOLIC_TARGET, METABOLIC_RATE_REAL,
        AIR, AIR_AND_WIND, CORE_HEAT_DELTA, CORE_RATE, BODY_HEAT_DELTA, THERMAL_DAMAGE
    }
    public enum NodeField {
        TEMPERATURE, SKIN_TEMPERATURE, HEAT_DELTA, PRIMARY_DELTA, SECONDARY_DELTA,
        INSULATION, WIND_RESISTANCE, CLOTHING_WETNESS, BODY_WETNESS, BODY_RESPONSE
    }

    public static float value(IsoGameCharacter owner, int index, Field field) {
        Target target = target(owner);
        float result = read(target.world(), target.id(), index, field.ordinal());
        if (!Float.isFinite(result))
            throw new IllegalStateException("Body damage is unavailable for this player frame");
        return result;
    }

    public static void set(IsoGameCharacter owner, int index, Field field, float value, boolean additive) {
        Target target = target(owner);
        requireChange(writeNative(target.world(), target.id(), index, field.ordinal(), value, additive));
    }

    public static float thermal(IsoGameCharacter owner, RegulatorField field, boolean ui) {
        return thermal(owner, -1, field.ordinal(), ui);
    }

    public static float thermal(IsoGameCharacter owner, int index, NodeField field, boolean ui) {
        return thermal(owner, index, field.ordinal(), ui);
    }

    private static float thermal(IsoGameCharacter owner, int index, int field, boolean ui) {
        Target target = target(owner);
        float result = readThermal(target.world(), target.id(), index, field, ui);
        if (!Float.isFinite(result))
            throw new IllegalStateException("Thermoregulation is unavailable for this player frame");
        return result;
    }

    public static void bandage(IsoGameCharacter owner, int index, boolean enabled, float life,
                               boolean alcoholic, String fullType) {
        Target target = target(owner);
        requireChange(bandageNative(target.world(), target.id(), index, enabled, life, alcoholic, fullType));
    }

    public static void splint(IsoGameCharacter owner, int index, boolean enabled, float factor) {
        Target target = target(owner);
        requireChange(splintNative(target.world(), target.id(), index, enabled, factor));
    }

    public static String careItem(IsoGameCharacter owner, int index, boolean splint) {
        Target target = target(owner);
        return careItemNative(target.world(), target.id(), index, splint);
    }

    public static void setCareItem(IsoGameCharacter owner, int index, boolean splint, String fullType) {
        Target target = target(owner);
        requireChange(setCareItemNative(target.world(), target.id(), index, splint, fullType));
    }

    public static byte[] capture(IsoGameCharacter owner, boolean thermalOnly) throws IOException {
        Target target = target(owner);
        byte[] state = captureNative(target.world(), target.id(), thermalOnly);
        if (state == null) throw new IOException("The current native body is unavailable for saving");
        return state;
    }

    public static void restore(IsoGameCharacter owner, byte[] state, boolean thermalOnly) throws IOException {
        Target target = target(owner);
        if (!restoreNative(target.world(), target.id(), state, thermalOnly))
            throw new IOException("The body snapshot is invalid or its native actor is not writable");
    }

    public static void adjustHealth(IsoGameCharacter owner, float points) {
        if (!Float.isFinite(points)) throw new IllegalArgumentException("Health change must be finite");
        Target target = target(owner);
        if (!adjustHealthNative(target.world(), target.id(), points))
            throw new IllegalStateException("The native body cannot recalculate health outside the simulation frame");
    }

    public static void updateClothing(IsoGameCharacter owner, float wetting, float drying) {
        if (!Float.isFinite(wetting) || !Float.isFinite(drying) || wetting < 0f || drying < 0f)
            throw new IllegalArgumentException("Clothing wetness rates must be nonnegative and finite");
        Target target = target(owner);
        if (!updateClothingNative(target.world(), target.id(), Math.min(100f, wetting), Math.min(100f, drying)))
            throw new IllegalStateException("Native clothing wetness requires a writable actor frame");
    }

    public static void updateIllness(IsoSurvivor owner) {
        Target target = target(owner);
        if (!updateIllnessNative(target.world(), target.id()))
            throw new IllegalStateException("Native illness requires a writable survivor frame");
    }

    public static float coldRisk(IsoGameCharacter owner) {
        Target target = target(owner);
        float risk = coldRiskNative(target.world(), target.id());
        if (!Float.isFinite(risk)) throw new IllegalStateException("Native cold risk requires a live survivor or player");
        return risk;
    }

    public static void updateThermal(IsoSurvivor owner, float metabolicTarget, double mass, float movementScale) {
        Target target = target(owner);
        if (!updateThermalNative(target.world(), target.id(), metabolicTarget, mass, movementScale))
            throw new IllegalStateException("Native thermoregulation requires a writable survivor frame");
    }

    private static void requireChange(boolean changed) {
        if (!changed)
            throw new IllegalStateException("The fork cannot apply this treatment to the active player");
    }

    private static native float read(long world, long actor, int index, int field);
    private static native float readThermal(long world, long actor, int index, int field, boolean ui);
    private static native boolean writeNative(long world, long actor, int index, int field, float value, boolean additive);
    private static native boolean bandageNative(long world, long actor, int index, boolean enabled, float life, boolean alcoholic, String fullType);
    private static native boolean splintNative(long world, long actor, int index, boolean enabled, float factor);
    private static native String careItemNative(long world, long actor, int index, boolean splint);
    private static native boolean setCareItemNative(long world, long actor, int index, boolean splint, String fullType);
    private static native byte[] captureNative(long world, long actor, boolean thermalOnly);
    private static native boolean restoreNative(long world, long actor, byte[] state, boolean thermalOnly);
    private static native boolean adjustHealthNative(long world, long actor, float points);
    private static native boolean updateClothingNative(long world, long actor, float wetting, float drying);
    private static native boolean updateIllnessNative(long world, long actor);
    private static native float coldRiskNative(long world, long actor);
    private static native boolean updateThermalNative(long world, long actor, float metabolicTarget, double mass,
                                                       float movementScale);
    public static native float coefficient(int index, int coefficient);
    public static native String displayName(int index, boolean blood);
}
