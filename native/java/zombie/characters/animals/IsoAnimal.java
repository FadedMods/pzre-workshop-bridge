package zombie.characters.animals;

import java.io.IOException;
import java.nio.ByteBuffer;
import java.util.ArrayList;
import pzre.bridge.NativeLua;
import se.krka.kahlua.vm.KahluaTable;
import zombie.ai.astar.AStarPathFinder.PathFindProgress;
import zombie.ai.astar.AStarPathFinderResult;
import zombie.characters.IsoGameCharacter;
import zombie.characters.IsoPlayer;
import zombie.characters.animals.behavior.BaseAnimalBehavior;
import zombie.characters.animals.datas.AnimalData;
import zombie.characters.animals.datas.AnimalGrowStage;
import zombie.core.skinnedmodel.advancedanimation.IAnimationVariableSlot;
import zombie.iso.IsoCell;
import zombie.iso.IsoDirections;
import zombie.iso.IsoGridSquare;
import zombie.iso.IsoMovingObject;
import zombie.pathfind.PathFindBehavior2;
import zombie.pathfind.PathFindBehavior2.BehaviorResult;

/** The Java view of an animal owned by the active bridge simulation. */
public final class IsoAnimal extends IsoPlayer {
    private static final class AnimalReference extends NativeLua.Reference {
        private AnimalReference(long token) { super(token); }
    }

    private final NativeLua.Reference reference;
    private final AStarPathFinderResult finder = new AStarPathFinderResult();
    private AnimalDefinitions definition;
    private AnimalData data;
    private BaseAnimalBehavior behavior;
    public final ArrayList<String> geneticDisorder = new ArrayList<>();
    public IsoPlayer luredBy, heldBy;
    public IsoGameCharacter atkTarget, fightingOpponent;
    public IsoMovingObject spottedChr;
    public float stressLevel;

    private IsoAnimal(long token) { reference = new AnimalReference(token); }

    private NativeLua.AnimalState state() { return NativeLua.animalState(reference); }

    @Override public boolean isAnimal() { return true; }
    public int getAnimalID() { return state().id(); }
    public String getAnimalType() { return state().type(); }
    public String getCustomName() { return state().name(); }
    public int getAge() { return state().age(); }
    public float getAnimalSize() { return state().size(); }
    public float getAnimalTrailerSize() {
        var animal = state();
        return animal.trailerBaseSize() * animal.size();
    }
    public float getAnimalWeight() { return state().weight(); }
    public boolean isWild() { return state().wild(); }
    public boolean isFemale() { return state().female(); }
    public boolean isBaby() { return state().baby(); }
    public boolean isExistInTheWorld() { return state().active(); }

    public AnimalDefinitions getAnimalDefinition() {
        if (definition == null) definition = new AnimalDefinitions(state().fleeZombies());
        return definition;
    }

    public AnimalData getData() {
        if (data == null) {
            var animal = state();
            var stage = animal.stageAge() >= 0 ? new AnimalGrowStage(animal.type(), animal.stageAge()) : null;
            data = new AnimalData(this, stage);
        }
        return data;
    }

    @Override public float getX() { return state().x(); }
    @Override public float getY() { return state().y(); }
    @Override public float getZ() { return state().z(); }
    @Override public float getHealth() { return state().health(); }
    public void copyFrom(IsoAnimal other) {}

    public void drawRope(IsoGridSquare square) {
        String bone = "Bip01_Neck";
        new zombie.core.skinnedmodel.animation.AnimationPlayer().getSkinningBoneIndex(bone, 0);
    }
    @Override public boolean isDead() { return state().health() <= 0; }
    @Override public boolean isMoving() { return state().moving(); }
    public boolean isAnimalMoving() { return isMoving(); }
    @Override public boolean isRunning() { return state().running(); }

    @Override public float getForwardDirectionX() { return state().forwardX(); }
    @Override public float getForwardDirectionY() { return state().forwardY(); }
    @Override public IsoDirections getDir() {
        var animal = state();
        return IsoDirections.fromAngle(animal.forwardX(), animal.forwardY());
    }
    public void setForwardDirection(float x, float y) { NativeLua.setAnimalDirection(reference, x, y); }

    public void pathToLocation(int x, int y, int z) { NativeLua.setAnimalPath(reference, x, y, z); }

    @Override public AStarPathFinderResult getFinder() {
        var animal = state();
        if (animal.pathFailed()) finder.progress = PathFindProgress.failed;
        else if (animal.moving()) finder.progress = PathFindProgress.found;
        else if (animal.pathQueued()) finder.progress = PathFindProgress.notyetfound;
        else finder.progress = PathFindProgress.notrunning;
        return finder;
    }

    /** Keep reflective animal path lookups on the concrete animal API. */
    @Override public PathFindBehavior2 getPathFindBehavior2() { return super.getPathFindBehavior2(); }

    public BehaviorResult updateNativePath() {
        NativeLua.stepAnimalPath(reference);
        return switch (getFinder().progress) {
            case failed -> BehaviorResult.Failed;
            case notrunning -> BehaviorResult.Succeeded;
            case found, notyetfound -> BehaviorResult.Working;
        };
    }

    @Override public boolean isBlockMovement() { return state().movementBlocked(); }

    public void setBlockMovement(boolean value) { NativeLua.setAnimalMovementBlocked(reference, value); }

    @Override public IAnimationVariableSlot setVariable(String name, boolean value) {
        if ("animalRunning".equalsIgnoreCase(name)) NativeLua.setAnimalRunning(reference, value);
        return super.setVariable(name, value);
    }

    /** Advances the world step that is currently calling AnimalWalkState.execute. */
    public void advanceNativeWalk() { NativeLua.advanceAnimalWalk(reference); }

    /** Companion mods inject the per-tick animal step here. */
    public void update() {}

    public void respondToSound() {}
    public void updateLured() {}
    public void checkZone() {}
    public void reattachBackToMom() {}
    public boolean shouldAnimalStressAboveGround() { return false; }
    public void removeFromWorld() {}
    public void updateStatsAway(int hours) {}

    @Override public KahluaTable getModData() { return NativeLua.animalModData(reference); }

    public boolean hasModData() { return !getModData().isEmpty(); }

    public BaseAnimalBehavior getBehavior() {
        if (behavior == null)
            behavior = new BaseAnimalBehavior(this);
        var animal = state();
        behavior.blockMovement = animal.movementBlocked();
        stressLevel = animal.stress();
        return behavior;
    }

    /** Cargo mods inject here when an animal is written with the world. */
    public void save(ByteBuffer buffer, boolean isDebugSave, boolean isNetworkSave) throws IOException {
    }

    /** Cargo mods inject here when an animal is read back with the world. */
    public void load(ByteBuffer input, int worldVersion, boolean isDebugSave) throws IOException {
    }

    @Override public IsoCell getCell() { return isExistInTheWorld() ? IsoCell.getInstance() : null; }

    @Override public IsoGridSquare getCurrentSquare() {
        var animal = state();
        var cell = IsoCell.getInstance();
        if (cell == null) return null;
        return cell.getGridSquare((int) Math.floor(animal.x()), (int) Math.floor(animal.y()), (int) Math.floor(animal.z()));
    }
}
