package zombie.characters.BodyDamage;

import pzre.bridge.NativeBodyDamage;
import pzre.bridge.NativeBodyDamage.Field;
import pzre.bridge.NativeHumanCombat;
import zombie.characters.IsoGameCharacter;

public final class BodyPart {
    private final BodyPartType type;
    private final IsoGameCharacter owner;

    BodyPart(BodyPartType type, IsoGameCharacter owner) {
        this.type = type;
        this.owner = owner;
    }

    public BodyPartType getType() { return type; }
    public int getIndex() { return type.index(); }
    public float getHealth() { return value(Field.PART_HEALTH); }
    public void ReduceHealth(float loss) { NativeHumanCombat.changePart(owner, getIndex(), loss); }
    public void AddHealth(float gain) { NativeHumanCombat.changePart(owner, getIndex(), -gain); }
    public float getScratchTime() { return value(Field.SCRATCH_TIME); }
    public float getCutTime() { return value(Field.CUT_TIME); }
    public float getBiteTime() { return value(Field.BITE_TIME); }
    public float getBleedingTime() { return value(Field.BLEEDING_TIME); }
    public float getBandageLife() { return value(Field.BANDAGE_LIFE); }
    public float getAlcoholLevel() { return value(Field.ALCOHOL_LEVEL); }
    public float getDeepWoundTime() { return value(Field.DEEP_WOUND_TIME); }
    public float getStitchTime() { return value(Field.STITCH_TIME); }
    public float getFractureTime() { return value(Field.FRACTURE_TIME); }
    public float getSplintFactor() { return value(Field.SPLINT_FACTOR); }
    public float getAdditionalPain() { return value(Field.ADDITIONAL_PAIN); }
    public float getAdditionalPain(boolean includeStiffness) {
        return value(includeStiffness ? Field.ADDITIONAL_PAIN_WITH_STIFFNESS : Field.ADDITIONAL_PAIN);
    }
    public float getWoundInfectionLevel() { return value(Field.WOUND_INFECTION_LEVEL); }
    public float getBurnTime() { return value(Field.BURN_TIME); }
    public float getLastTimeBurnWash() { return value(Field.LAST_BURN_WASH); }
    public float getStiffness() { return value(Field.STIFFNESS); }
    public float getPlantainFactor() { return value(Field.PLANTAIN); }
    public float getComfreyFactor() { return value(Field.COMFREY); }
    public float getGarlicFactor() { return value(Field.GARLIC); }
    public float getPain() { return value(Field.PART_PAIN); }
    public boolean scratched() { return flag(Field.SCRATCHED); }
    public boolean isCut() { return flag(Field.CUT); }
    public boolean bitten() { return flag(Field.BITTEN); }
    public boolean bleeding() { return flag(Field.BLEEDING); }
    public boolean bandaged() { return flag(Field.BANDAGED); }
    public boolean isInfectedWound() { return flag(Field.INFECTED_WOUND); }
    public boolean IsInfected() { return flag(Field.PART_INFECTED); }
    public boolean haveGlass() { return flag(Field.GLASS); }
    public boolean deepWounded() { return flag(Field.DEEP_WOUNDED); }
    public boolean isDeepWounded() { return deepWounded(); }
    public boolean stitched() { return flag(Field.STITCHED); }
    public boolean isSplint() { return flag(Field.SPLINT); }
    public boolean isBurnt() { return flag(Field.BURNT); }
    public boolean isNeedBurnWash() { return flag(Field.NEED_BURN_WASH); }
    public boolean HasInjury() { return flag(Field.HAS_INJURY); }
    public boolean isBandageDirty() { return flag(Field.DIRTY_BANDAGE); }

    public void setBandaged(boolean enabled, float life) { setBandaged(enabled, life, false, null); }
    public void setBandaged(boolean enabled, float life, boolean alcoholic, String fullType) {
        NativeBodyDamage.bandage(owner, getIndex(), enabled, life, alcoholic, fullType);
    }
    public String getBandageType() { return NativeBodyDamage.careItem(owner, getIndex(), false); }
    public void setBandageType(String fullType) { NativeBodyDamage.setCareItem(owner, getIndex(), false, fullType); }
    public void setSplint(boolean enabled, float factor) { NativeBodyDamage.splint(owner, getIndex(), enabled, factor); }
    public String getSplintItem() { return NativeBodyDamage.careItem(owner, getIndex(), true); }
    public void setSplintItem(String fullType) { NativeBodyDamage.setCareItem(owner, getIndex(), true, fullType); }
    public void setScratchTime(float time) { set(Field.SCRATCH_TIME, time); }
    public void setCutTime(float time) { set(Field.CUT_TIME, time); }
    public void setBiteTime(float time) { set(Field.BITE_TIME, time); }
    public void setBleedingTime(float time) { set(Field.BLEEDING_TIME, time); }
    public void setBandageLife(float life) { set(Field.BANDAGE_LIFE, life); }
    public void setAlcoholLevel(float level) { set(Field.ALCOHOL_LEVEL, level); }
    public void setDeepWoundTime(float time) { set(Field.DEEP_WOUND_TIME, time); }
    public void setStitchTime(float time) { set(Field.STITCH_TIME, time); }
    public void setFractureTime(float time) { set(Field.FRACTURE_TIME, time); }
    public void setSplintFactor(float factor) { set(Field.SPLINT_FACTOR, factor); }
    public void setAdditionalPain(float pain) { set(Field.ADDITIONAL_PAIN, pain); }
    public void setWoundInfectionLevel(float level) { set(Field.WOUND_INFECTION_LEVEL, level); }
    public void setBurnTime(float time) { set(Field.BURN_TIME, time); }
    public void setLastTimeBurnWash(float time) { set(Field.LAST_BURN_WASH, time); }
    public void setStiffness(float stiffness) { set(Field.STIFFNESS, stiffness); }
    public void addStiffness(float amount) { NativeBodyDamage.set(owner, getIndex(), Field.STIFFNESS, amount, true); }
    public void setPlantainFactor(float factor) { set(Field.PLANTAIN, factor); }
    public void setComfreyFactor(float factor) { set(Field.COMFREY, factor); }
    public void setGarlicFactor(float factor) { set(Field.GARLIC, factor); }
    public void setInfectedWound(boolean infected) { set(Field.INFECTED_WOUND, infected ? 1.f : 0.f); }
    public void setHaveGlass(boolean glass) { set(Field.GLASS, glass ? 1.f : 0.f); }
    public void setNeedBurnWash(boolean wash) { set(Field.NEED_BURN_WASH, wash ? 1.f : 0.f); }

    private boolean flag(Field field) { return value(field) != 0.f; }
    private float value(Field field) { return NativeBodyDamage.value(owner, type.index(), field); }
    private void set(Field field, float value) { NativeBodyDamage.set(owner, getIndex(), field, value, false); }
}
