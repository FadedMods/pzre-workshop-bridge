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

    public IsoMetaGrid getMetaGrid() {
        IsoCell cell = currentCell;
        return cell == null ? null : cell.metadata();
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
        NativeWorldLifecycle.forward(NativeWorldLifecycle.UPDATE);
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
}
