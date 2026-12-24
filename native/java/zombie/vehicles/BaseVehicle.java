package zombie.vehicles;

import java.util.ArrayList;
import java.util.List;
import org.joml.Vector3f;
import pzre.bridge.NativeActors;
import zombie.characters.IsoGameCharacter;
import zombie.characters.IsoPlayer;
import zombie.characters.animals.IsoAnimal;
import zombie.iso.IsoCell;
import zombie.iso.IsoGridSquare;
import zombie.iso.IsoMovingObject;
import zombie.iso.IsoObject;
import zombie.iso.objects.IsoDeadBody;
import zombie.scripting.objects.VehicleScript;

/** A vehicle in the native world. */
public final class BaseVehicle extends IsoMovingObject {
    private final int id;
    private float jniSpeed;
    private float totalAnimalSize;
    private final ArrayList<IsoAnimal> trailerAnimals = new ArrayList<>();
    private final ArrayList<IsoDeadBody> trailerCorpses = new ArrayList<>();

    public BaseVehicle(int id) { this.id = id; }

    public void addAnimalInTrailer(IsoAnimal animal) {
        if (animal != null && !trailerAnimals.contains(animal)) {
            trailerAnimals.add(animal);
            recalcAnimalSize();
        }
    }

    public void addAnimalFromHandsInTrailer(IsoAnimal animal, IsoPlayer player) {
        addAnimalInTrailer(animal);
    }

    public void addAnimalInTrailer(IsoDeadBody body) {
        if (body != null && !trailerCorpses.contains(body))
            trailerCorpses.add(body);
    }

    public void addAnimalFromHandsInTrailer(IsoDeadBody body, IsoPlayer player) {
        addAnimalInTrailer(body);
    }

    public IsoObject removeAnimalFromTrailer(IsoAnimal animal) {
        zombie.popman.animal.AnimalInstanceManager.getInstance();
        if (animal != null)
            animal.copyFrom(animal);
        if (trailerAnimals.remove(animal))
            recalcAnimalSize();
        return animal;
    }

    public List<IsoAnimal> getAnimalsInTrailer() { return List.copyOf(trailerAnimals); }

    public ArrayList<IsoAnimal> getAnimals() { return trailerAnimals; }

    public float getCurrentTotalAnimalSize() { return totalAnimalSize; }

    private void recalcAnimalSize() {
        float size = 0.f;
        for (IsoAnimal animal : trailerAnimals) size += animal.getAnimalTrailerSize();
        totalAnimalSize = size;
    }

    public int nativeId() { return id; }

    public VehicleScript getScript() { return NativeActors.vehicleScript(id); }

    public String getScriptName() {
        var script = getScript();
        return script == null ? null : script.getFullName();
    }

    public IsoGameCharacter getCharacter(int seat) { return NativeActors.vehicleOccupant(this, seat); }
    public IsoGameCharacter getDriver() { return getCharacter(0); }
    public int getSeat(IsoGameCharacter character) { return NativeActors.vehicleSeat(this, character); }

    public int getMaxPassengers() {
        var value = NativeActors.vehicleData(id);
        return value == null ? 0 : value.passengerCount();
    }

    @Override public IsoGridSquare getCurrentSquare() {
        var value = NativeActors.vehicleData(id);
        IsoCell cell = IsoCell.getInstance();
        return cell == null || value == null ? null : cell.getGridSquare(
                (int)Math.floor(value.x()), (int)Math.floor(value.y()), (int)Math.floor(value.z()));
    }

    @Override public IsoCell getCell() { return IsoCell.getInstance(); }
    @Override public float getX() { return position().x(); }
    @Override public float getY() { return position().y(); }
    @Override public float getZ() { return position().z(); }

    private NativeActors.VehicleData position() {
        var value = NativeActors.vehicleData(id);
        if (value == null) throw new IllegalStateException("Vehicle is outside the active native roster");
        return value;
    }

    public enum Authorization { Local, Remote, Server }

    public void updateBulletStats() {}

    public void updateBulletStatsWheel(int wheel, float[] contact, Vector3f position, float suspension, int surface, double impulse, double delta) {}

    public void setSpeedKmHour(float speed) { jniSpeed = speed; }

    public float getCurrentSpeedKmHour() { return jniSpeed; }

    public void removeFromWorld() {}

    public void update() {}

    public void setNetPlayerAuthorization(Authorization authorization, int seat) {}

    public void tryStartEngine() {}

    public void tryStartEngine(boolean hotwire) {}

    public boolean isEnterBlocked(IsoGameCharacter character, int seat) { return false; }

    public boolean enter(int seat, IsoGameCharacter character, Vector3f position) { return false; }

    public boolean enterRSync(int seat, IsoGameCharacter character, BaseVehicle vehicle) { return false; }

    public void resumeRunningAfterLoad() {}

    public void engineDoRunning() {}

    public void engineDoStalling() {}

    public boolean isEngineRunning() { return false; }

    public boolean isEngineSounding() { return false; }

    public boolean isKeyboardControlled() { return false; }

    public int getJoypad() { return -1; }

    public void addDamageFront(int amount) {}

    public void addDamageRear(int amount) {}

    public void addDamageFrontHitAChr(int amount) {}

    public void addDamageRearHitAChr(int amount) {}

    public short getId() {
        if (Integer.compareUnsigned(id, 0xffff) > 0)
            throw new IllegalStateException("Native vehicle ID exceeds the stock vehicle ID range");
        return (short) id;
    }

    public static class WheelInfo {
        public float steering;
        public float rotation;
        public float skidInfo;
        public float suspensionLength;
        public WheelInfo() { }
    }

    public static float centerOfMassMagic;
    public org.joml.Vector3f jniLinearVelocity;
    public short vehicleId;
    public boolean canAccessContainer(int p0, zombie.characters.IsoGameCharacter p1) { return false; }
    public float getAngleY() { return 0; }
    public float getBatteryCharge() { return 1.0f; }
    public zombie.vehicles.VehiclePart getClosestWindow(zombie.characters.IsoGameCharacter p0) { return null; }
    public org.joml.Vector3f getForwardVector(org.joml.Vector3f p0) { return null; }
    public zombie.vehicles.VehiclePart getHeater() { return null; }
    public org.joml.Vector3f getIntersectPoint(org.joml.Vector3f p0, org.joml.Vector3f p1, org.joml.Vector3f p2) { return null; }
    public zombie.vehicles.VehiclePart getLightByIndex(int p0) { return null; }
    public int getLightCount() { return 0; }
    public zombie.vehicles.VehiclePart getPartByIndex(int p0) { return null; }
    public int getPartCount() { return 0; }
    public zombie.pathfind.VehiclePoly getPoly() { return null; }
    public boolean getStoplightsOn() { return false; }
    public org.joml.Vector3f getUpVector(org.joml.Vector3f p0) { return null; }
    public zombie.vehicles.VehiclePart getUseablePart(zombie.characters.IsoGameCharacter p0) { return null; }
    public org.joml.Vector3f getWorldPos(float p0, float p1, float p2, org.joml.Vector3f p3) { return null; }
    public void updateLights() {  }
}
