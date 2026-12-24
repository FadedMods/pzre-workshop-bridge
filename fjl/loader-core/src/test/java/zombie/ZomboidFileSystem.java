package zombie;

import java.util.ArrayList;

public final class ZomboidFileSystem {
    public static final ZomboidFileSystem instance = new ZomboidFileSystem();
    public final ArrayList<String> mods = new ArrayList<>();
    public ArrayList<String> getModIDs() { return mods; }
}
