package zombie;

import pzre.bridge.NativeActors;
import zombie.characters.IsoZombie;
import zombie.popman.ZombiePopulationManager;

/** Emits the fork's gameplay noise used by zombie hearing. */
public final class WorldSoundManager {
    public static final WorldSoundManager instance = new WorldSoundManager();

    public WorldSound addSound(Object source, int x, int y, int z, int radius, int volume) {
        return addSound(source, x, y, z, radius, volume, false);
    }

    public WorldSound addSound(Object source, int x, int y, int z, int radius, int volume, boolean stressHumans) {
        var player = NativeActors.localPlayer();
        if (player == null || !NativeActors.emitWorldSound(player.world(), x, y, z, radius, volume))
            return null;
        var sound = new WorldSound(source, x, y, z, radius, volume, stressHumans);
        ZombiePopulationManager.instance.addWorldSound(sound, false);
        return sound;
    }

    public static final class WorldSound {
        public final Object source;
        public final int x;
        public final int y;
        public final int z;
        public final int radius;
        public final int volume;
        public final boolean stresshumans;
        public final boolean stressZombies;
        public final boolean sourceIsZombie;

        private WorldSound(Object source, int x, int y, int z, int radius, int volume, boolean stressHumans) {
            this.source = source;
            this.x = x;
            this.y = y;
            this.z = z;
            this.radius = radius;
            this.volume = volume;
            this.stresshumans = stressHumans;
            this.stressZombies = true;
            this.sourceIsZombie = source instanceof IsoZombie;
        }
    }
}
