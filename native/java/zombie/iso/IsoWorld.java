package zombie.iso;

import pzre.bridge.NativeActors;
import pzre.bridge.NativeWorld;
import pzre.bridge.NativeWorldLifecycle;

/** The part of the stock world lifecycle backed by the fork's live cell draw. */
public final class IsoWorld {
    public static final int WorldVersion = 253;
    public static volatile IsoWorld instance = new IsoWorld();
    public IsoCell currentCell;
    private boolean initialized;

    public IsoCell getCell() {
        return currentCell;
    }

    private final IsoMetaGrid fallbackMetaGrid = new IsoMetaGrid();

    public IsoMetaGrid getMetaGrid() {
        IsoCell cell = currentCell;
        IsoMetaGrid grid = cell == null ? null : cell.metadata();
        return grid != null ? grid : fallbackMetaGrid;
    }

    public String getWorld() {
        return NativeWorld.saveName();
    }

    public static int getWorldVersion() { return WorldVersion; }
    public static boolean getZombiesEnabled() { return true; }
    public int getFrameNo() { return (int) NativeActors.simulationFrame(); }

    public void init() {
        initialized = NativeWorldLifecycle.forward(NativeWorldLifecycle.INIT);
    }

    public void update() {
        updateInternal();
    }

    private void updateInternal() {
        try {
            NativeWorldLifecycle.forward(NativeWorldLifecycle.UPDATE);
        } catch (UnsatisfiedLinkError ignored) {
        }
    }

    public void KillCell() {
        if (instance == this) {
            IsoCell.retire();
            instance = new IsoWorld();
        }
    }

    public void render() {
        IsoCell cell = currentCell;
        if (cell == null)
            throw new IllegalStateException("The native world has no active cell");
        cell.render();
    }

    private static void dispatchNativeLifecycle(int phase) {
        switch (phase) {
            case NativeWorldLifecycle.INIT -> {
                IsoWorld previous = instance;
                IsoWorld next = new IsoWorld();
                instance = next;
                try {
                    next.init();
                } finally {
                    if (!next.initialized)
                        instance = previous;
                }
            }
            case NativeWorldLifecycle.UPDATE -> instance.update();
            case NativeWorldLifecycle.CLOSE -> {
                IsoWorld world = instance;
                if (world.currentCell != null)
                    world.KillCell();
            }
        }
    }
    /** Stock zombie score comparator. */
    public static class CompScoreToPlayer implements java.util.Comparator<zombie.characters.IsoZombie> {
        public int compare(zombie.characters.IsoZombie a, zombie.characters.IsoZombie b) { return 0; }
        public float getScore(zombie.characters.IsoZombie zombie) { return 0f; }
    }

    public void sceneCullZombies() {  }
    public void sceneCullAnimals() {  }
    public void renderWeatherFX() {  }

    public void FinishAnimation() {  }
    public zombie.iso.worldgen.maps.BiomeMap getBiomeMap() { return null; }
    public zombie.iso.worldgen.WorldGenChunk getWgChunk() { return null; }
    public boolean isHydroPowerOn() { return true; }
    public boolean isValidSquare(int p0, int p1, int p2) { return true; }
}
