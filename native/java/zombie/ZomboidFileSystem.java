package zombie;

import pzre.bridge.NativeWorld;

/** Save directory Deadflow uses for its population journal. */
public final class ZomboidFileSystem {
    public static final ZomboidFileSystem instance = new ZomboidFileSystem();

    private ZomboidFileSystem() {}

    public String getCurrentSaveDir() {
        String directory = NativeWorld.saveDirectory();
        if (directory == null)
            throw new IllegalStateException("The native world has no active save directory");
        return directory;
    }
}
