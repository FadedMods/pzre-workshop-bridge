package zombie;

import java.io.File;
import java.io.FileFilter;
import java.io.IOException;
import java.net.URI;
import java.util.ArrayList;
import java.util.List;
import pzre.bridge.NativeWorld;
import zombie.gameStates.ChooseGameInfo;
import zombie.iso.enums.ChunkGenerationStatus;

/** Bridge file system facade: directories come from the native runtime. */
public final class ZomboidFileSystem {
    public static final ZomboidFileSystem instance = new ZomboidFileSystem();

    private static volatile List<String> loadedMods = List.of();
    private static volatile java.nio.file.Path stockMediaRoot;
    private static volatile List<java.nio.file.Path> modMediaRoots = List.of();
    private volatile String cacheDir;

    private ZomboidFileSystem() {}

    public static void setMediaRoots(java.nio.file.Path stockMedia, List<java.nio.file.Path> modRoots) {
        stockMediaRoot = stockMedia;
        modMediaRoots = modRoots == null ? List.of() : List.copyOf(modRoots);
    }

    private static String resolveMediaPath(String path) {
        if (path == null || path.isEmpty()) return path;
        File direct = new File(path);
        if (direct.isAbsolute() && direct.exists()) return direct.getPath();
        String norm = path.replace('\\', '/');
        while (norm.startsWith("/")) norm = norm.substring(1);
        String relUnderMedia = norm.regionMatches(true, 0, "media/", 0, 6) ? norm.substring(6) : norm;
        for (int i = modMediaRoots.size() - 1; i >= 0; i--) {
            java.nio.file.Path candidate = modMediaRoots.get(i).resolve(relUnderMedia);
            if (java.nio.file.Files.exists(candidate)) return candidate.toAbsolutePath().toString();
        }
        if (direct.exists()) return direct.getAbsolutePath();
        java.nio.file.Path stock = stockMediaRoot;
        if (stock != null) {
            java.nio.file.Path candidate = stock.resolve(relUnderMedia);
            if (java.nio.file.Files.exists(candidate)) return candidate.toAbsolutePath().toString();
        }
        return path;
    }

    private static String saveRoot() {
        String directory = NativeWorld.saveDirectory();
        return directory != null ? directory : System.getProperty("user.dir", ".");
    }

    private String cacheRoot() {
        String configured = cacheDir;
        return configured != null ? configured : saveRoot();
    }

    private static String join(String base, String... parts) {
        String result = base;
        for (String part : parts) {
            if (part == null || part.isEmpty()) continue;
            result = result.endsWith(File.separator) || result.endsWith("/")
                ? result + part : result + File.separator + part;
        }
        return result;
    }

    public boolean isInitialized() { return true; }
    public void init() throws IOException { }

    public String getCurrentSaveDir() {
        String directory = NativeWorld.saveDirectory();
        return directory == null ? "" : directory;
    }

    public String getFileNameInCurrentSave(String name) { return join(getCurrentSaveDir(), name); }
    public String getFileNameInCurrentSave(String sub, String name) { return join(getCurrentSaveDir(), sub, name); }
    public String getFileNameInCurrentSave(String sub, String sub2, String name) {
        return join(getCurrentSaveDir(), sub, sub2, name);
    }
    public File getFileInCurrentSave(String name) { return new File(getFileNameInCurrentSave(name)); }
    public File getFileInCurrentSave(String sub, String name) { return new File(getFileNameInCurrentSave(sub, name)); }
    public File getFileInCurrentSave(String sub, String sub2, String name) {
        return new File(getFileNameInCurrentSave(sub, sub2, name));
    }

    public String getSaveDir() { return saveRoot(); }
    public String getSaveDirSub(String sub) { return join(saveRoot(), sub); }
    public String getGameModeCacheDir() { return cacheRoot(); }
    public void setCacheDir(String directory) { cacheDir = directory; }
    public String getCacheDir() { return cacheRoot(); }
    public String getCacheDirSub(String sub) { return join(cacheRoot(), sub); }
    public String getScreenshotDir() { return join(cacheRoot(), "screenshots"); }
    public String getScreenshotDirSub(String sub) { return join(getScreenshotDir(), sub); }
    public String getMessagingDir() { return join(cacheRoot(), "messaging"); }
    public String getMessagingDirSub(String sub) { return join(getMessagingDir(), sub); }
    public String getAbsoluteWorkDir() { return saveRoot(); }
    public String getLocalWorkDir() { return saveRoot(); }
    public String getLocalWorkDirSub(String sub) { return join(saveRoot(), sub); }

    public URI getMediaLowercaseURI() {
        java.nio.file.Path stock = stockMediaRoot;
        return (stock != null ? stock.toFile() : new File(saveRoot())).toURI();
    }
    public File getMediaRootFile() {
        java.nio.file.Path stock = stockMediaRoot;
        return stock != null ? stock.toFile() : new File(saveRoot());
    }
    public String getMediaRootPath() {
        java.nio.file.Path stock = stockMediaRoot;
        return stock != null ? stock.toAbsolutePath().toString() : saveRoot();
    }
    public File getMediaFile(String path) { return new File(resolveMediaPath(path)); }
    public String getMediaPath(String path) { return resolveMediaPath(path); }
    public File getAnimsXFile() { return new File(join(saveRoot(), "anims_X")); }
    public String getAnimSetsPath() { return join(saveRoot(), "animsets"); }
    public String getActionGroupsPath() { return join(saveRoot(), "actiongroups"); }

    public File getCanonicalFile(File file, String child) { return getCanonicalFile(new File(file, child)); }
    public File getCanonicalFile(File file) {
        try {
            return file.getCanonicalFile();
        } catch (IOException failure) {
            return file.getAbsoluteFile();
        }
    }
    public File getCanonicalFile(String path) { return getCanonicalFile(new File(path)); }
    public String getCanonicalPath(File file) { return getCanonicalFile(file).getPath(); }
    public String getCanonicalPath(String path) { return getCanonicalPath(new File(path)); }
    public URI getCanonicalURI(String path) { return getCanonicalFile(path).toURI(); }

    public static boolean ensureFolderExists(String path) { return ensureFolderExists(new File(path)); }
    public static boolean ensureFolderExists(File folder) {
        return folder.isDirectory() || folder.mkdirs();
    }

    public void searchFolders(File root) { }
    public Object[] getAllPathsContaining(String fragment) { return new Object[0]; }
    public Object[] getAllPathsContaining(String fragment, String extension) { return new Object[0]; }
    public synchronized String getString(String path) { return resolveMediaPath(path); }
    public synchronized String getDirectoryString(String path) { return resolveMediaPath(path); }
    public synchronized boolean isKnownFile(String path) {
        if (path == null) return false;
        return new File(resolveMediaPath(path)).isFile();
    }
    public String getAbsolutePath(String path) { return new File(resolveMediaPath(path)).getAbsolutePath(); }
    public void Reset() { }
    public void resetModCaches() { }
    public void resetModFolders() { }
    public void getInstalledItemModsFolders(List<String> folders) { }
    public void getStagedItemModsFolders(List<String> folders) { }
    public String getModVersionDirName(java.nio.file.Path path) {
        return path == null ? "" : String.valueOf(path.getFileName());
    }
    public void setModFoldersOrder(String order) { }
    public synchronized void getAllModFolders(List<String> folders) { }
    public int getGameVersionIntFromName(String name) { return 0; }
    public ArrayList<ChooseGameInfo.Mod> getWorkshopItemMods(long itemId) { return new ArrayList<>(); }
    public void setModIdToDir(String id, String directory) { }
    public ChooseGameInfo.Mod searchForModInfo(File root, String id,
                                               ArrayList<ChooseGameInfo.Mod> mods) { return null; }
    public void loadMod(String id) {
        if (id != null && !loadedMods.contains(id)) {
            var next = new ArrayList<>(loadedMods);
            next.add(id);
            loadedMods = List.copyOf(next);
        }
    }
    public void loadMods(String id) { loadMod(id); }
    public String loadModsAux(List<String> ids, List<String> required) {
        if (ids != null) ids.forEach(this::loadMod);
        return null;
    }
    public void loadMods(List<String> ids) {
        loadedMods = ids == null ? List.of() : List.copyOf(ids);
    }
    public void loadMods(ArrayList<String> ids) {
        loadedMods = ids == null ? List.of() : List.copyOf(ids);
    }
    public static List<String> loadedMods() { return loadedMods; }
    public List<String> getModIDs() { return new ArrayList<>(loadedMods); }
    public String getModDir(String id) { return null; }
    public String getModStorageDir(String id) { return null; }
    public String getModIdForFile(String path) { return null; }
    public ChooseGameInfo.Mod getModInfoForDir(String directory) { return null; }
    public ChunkGenerationStatus isModded(String path) { return null; }
    public String getRelativeFile(File file) { return file == null ? "" : file.getPath(); }
    public String getRelativeFile(String path) { return path; }
    public String getRelativeFile(URI base, File file) { return getRelativeFile(file); }
    public String getRelativeFile(URI base, String path) { return path; }
    public String getAnimName(URI base, File file) { return file == null ? "" : file.getName(); }
    public String resolveRelativePath(String base, String path) { return join(base == null ? "" : base, path); }
    public void saveModsFile() { }
    public void loadModPackFiles() { }
    public void loadModTileDefs() { }
    public void loadModTileDefPropertyStrings() { }
    public void loadFileGuidTable() { }
    public FileGuidTable getFileGuidTable() { return null; }
    public String getFilePathFromGuid(String guid) { return null; }
    public String getGuidFromFilePath(String path) { return null; }
    public String resolveFileOrGUID(String path) { return path; }
    public boolean isValidFilePathGuid(String path) { return false; }

    public static File[] listAllDirectories(String root, FileFilter filter, boolean recursive) {
        return listAllDirectories(new File(root), filter, recursive);
    }
    public static File[] listAllDirectories(File root, FileFilter filter, boolean recursive) {
        File[] children = filter == null ? root.listFiles(File::isDirectory) : root.listFiles(filter);
        return children == null ? new File[0] : children;
    }
    public static File[] listAllFiles(String root, FileFilter filter, boolean recursive) {
        return listAllFiles(new File(root), filter, recursive);
    }
    public static File[] listAllFiles(File root, FileFilter filter, boolean recursive) {
        File[] children = filter == null ? root.listFiles(File::isFile) : root.listFiles(filter);
        return children == null ? new File[0] : children;
    }
    public static File[] listAllFiles(File root) { return listAllFiles(root, null, false); }
    public void walkGameAndModFiles(String path, boolean followSymlinks, IWalkFilesVisitor visitor) { }
    public String[] resolveAllDirectories(String path, FileFilter filter, boolean recursive) { return new String[0]; }
    public String[] resolveAllFiles(String path, FileFilter filter, boolean recursive) { return new String[0]; }
    public String normalizeFolderPath(String path) {
        if (path == null) return null;
        String normalized = path.replace('\\', '/');
        return normalized.endsWith("/") ? normalized : normalized + "/";
    }
    public static String processFilePath(String path, char separator) {
        return path == null ? null : path.replace('/', separator).replace('\\', separator);
    }
    public boolean tryDeleteFile(String path) {
        try {
            return java.nio.file.Files.deleteIfExists(java.nio.file.Path.of(path));
        } catch (IOException | RuntimeException failure) {
            return false;
        }
    }
    public static boolean deleteDirectory(String path) {
        File root = new File(path);
        File[] children = root.listFiles();
        if (children != null) for (File child : children) {
            if (child.isDirectory()) deleteDirectory(child.getPath());
            else child.delete();
        }
        return root.delete();
    }

    /** Stock file-walk visitor contract. */
    public interface IWalkFilesVisitor {
        void visit(File file);
    }

    public static class PZFolder {
        public PZFolder() { }
    
        public java.io.File canonicalFile;
        public java.net.URI lowercaseUri;
}

    public static class PZModFolder {
        public PZModFolder() { }
    
        public zombie.ZomboidFileSystem.PZFolder common;
        public zombie.ZomboidFileSystem.PZFolder version;
}
}
