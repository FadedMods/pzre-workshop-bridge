package zombie.popman;

import java.nio.ByteBuffer;
import zombie.WorldSoundManager;
import zombie.characters.IsoZombie;
import zombie.iso.IsoChunk;
import zombie.iso.IsoMetaGrid;

/** Population authority Deadflow injects around the stock simulation. */
public final class ZombiePopulationManager {
    public static final ZombiePopulationManager instance = new ZombiePopulationManager();

    public void init(IsoMetaGrid meta) {}

    public void updateMain() {}

    public void virtualizeZombie(IsoZombie zombie) {}

    public void addChunkToWorld(IsoChunk chunk) {}

    public void removeChunkFromWorld(IsoChunk chunk) {}

    public void requestSaveCell(int x, int y) {}

    public void processPendingSaveCells() {}

    public void save() {}

    public void stop() {}

    public void onConfigReloaded() {}

    public void addWorldSound(WorldSoundManager.WorldSound sound, boolean remote) {}

    private static native void n_init(boolean server, boolean client, int a, int b, int c, int d);
    private static native void n_config(float a, float b, float c, int d, float e, float f, float g, float h, int i);
    private static native void n_configFloat(String name, float value);
    private static native void n_configInt(String name, int value);
    private static native void n_setSpawnOrigins(int[] origins);
    private static native void n_setOutfitNames(String[] names);
    private static native void n_updateMain(float delta, double hours);
    private static native boolean n_hasDataForThread();
    private static native boolean n_readyToPause();
    private static native void n_updateThread();
    private static native boolean n_shouldWait();
    private static native void n_save();
    private static native void n_saveCell(int x, int y);
    private static native void n_stop();
    private static native void n_addZombie(float x, float y, float z, byte flags, int a, int b, int c, int d, int e);
    private static native int n_registerZombie(float x, float y, float z, byte flags, int a, int b, int c);
    private static native void n_releaseZombie(int id);
    private static native void n_aggroTarget(int a, int b, int c);
    private static native void n_loadChunk(int x, int y, boolean loaded);
    private static native void n_loadedAreas(int count, int[] areas, boolean loaded);
    private static native void n_updateRealZombies(int count, int[] ids, float[] positions);
    protected static native void n_spawnHorde(int x, int y, int z, int count, float a, float b, int outfit);
    private static native void n_worldSound(int x, int y, int z, int radius);
    private static native int n_getAddZombieCount();
    private static native int n_getAddZombieData(int index, ByteBuffer buffer);
    private static native boolean n_hasRadarData();
    private static native void n_requestRadarData();
    private static native int n_getRadarZombieData(float[] data);
}
