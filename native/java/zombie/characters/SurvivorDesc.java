package zombie.characters;

import java.util.concurrent.atomic.AtomicInteger;
import zombie.core.skinnedmodel.visual.HumanVisual;
import zombie.core.skinnedmodel.visual.IHumanVisual;

/** Identity and authored traits for a survivor before world placement. */
public final class SurvivorDesc implements IHumanVisual {
    private static final AtomicInteger idCount = new AtomicInteger();

    private final HumanVisual humanVisual = new HumanVisual(this);
    private int id = idCount.getAndIncrement();
    private String forename = "None";
    private String surname = "None";
    private String voicePrefix = "VoiceFemale";
    private boolean female = true;
    private boolean dead;
    private IsoGameCharacter instance;
    private float bravery = 1f;
    private float aggressiveness = 1f;
    private float compassion = 1f;
    private float friendliness;
    private float loner;

    public SurvivorDesc() {}
    public SurvivorDesc(boolean initializeWorld) { this(); }

    public static int getIDCount() { return idCount.get(); }
    public static void setIDCount(int count) { idCount.set(count); }
    public int getID() { return id; }
    public void setID(int id) { this.id = id; }

    public String getForename() { return forename; }
    public void setForename(String forename) { this.forename = forename; }
    public String getSurname() { return surname; }
    public void setSurname(String surname) { this.surname = surname; }
    public String getFullname() { return forename + " " + surname; }
    public String getVoicePrefix() { return voicePrefix; }
    public void setVoicePrefix(String voicePrefix) { this.voicePrefix = voicePrefix; }
    @Override public boolean isFemale() { return female; }
    public void setFemale(boolean female) { this.female = female; }
    @Override public boolean isZombie() { return false; }
    @Override public boolean isSkeleton() { return false; }
    @Override public HumanVisual getHumanVisual() { return humanVisual; }
    public boolean isDead() { return dead; }
    public void setDead(boolean dead) { this.dead = dead; }
    public IsoGameCharacter getInstance() { return instance; }
    public void setInstance(IsoGameCharacter character) { instance = character; }

    public float getBravery() { return bravery; }
    public void setBravery(float value) { bravery = value; }
    public float getAggressiveness() { return aggressiveness; }
    public void setAggressiveness(float value) { aggressiveness = value; }
    public float getCompassion() { return compassion; }
    public void setCompassion(float value) { compassion = value; }
    public float getFriendliness() { return friendliness; }
    public void setFriendliness(float value) { friendliness = value; }
    public float getLoner() { return loner; }
    public void setLoner(float value) { loner = value; }
}
