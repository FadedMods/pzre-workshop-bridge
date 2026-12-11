package pzre.bridge;

import java.io.IOException;
import java.lang.reflect.Method;
import java.nio.file.Files;
import java.nio.file.Path;
import java.security.DigestInputStream;
import java.security.MessageDigest;
import java.security.NoSuchAlgorithmException;
import java.util.HashMap;
import java.util.HexFormat;
import java.util.LinkedHashMap;
import java.util.Map;
import java.util.TreeMap;
import zombie.MapCollisionData;
import zombie.SandboxOptions;
import zombie.VirtualZombieManager;
import zombie.characters.IsoZombie;
import zombie.iso.IsoCell;
import zombie.iso.IsoChunk;
import zombie.iso.IsoWorld;
import zombie.popman.ZombiePopulationManager;

/** Connects Deadflow's world population manager to the pinned native simulation. */
final class PopulationAuthority {
    private static final int CHUNK_SIZE = 8;
    private static final String CHECKPOINT_FORMAT = "deadflow-population-v1";
    private static ClassLoader plugin;
    private static PopulationAuthority active;
    private static long attempted = Long.MIN_VALUE;

    private final long world;
    private final ZombiePopulationManager manager;
    private final PopulationHooks hooks;
    private final Path journal;
    private final Map<ChunkPosition, IsoChunk> loaded = new LinkedHashMap<>();
    private int tick;
    private ChunkPosition center;

    private record ChunkPosition(int x, int y) {
        static ChunkPosition at(float x, float y) {
            return new ChunkPosition((int) Math.floor(x / CHUNK_SIZE), (int) Math.floor(y / CHUNK_SIZE));
        }
    }

    private record PopulationHooks(Method ready, Method save, Method identity, Method adopt, Method virtualize) {
        static PopulationHooks read(ClassLoader loader) throws ReflectiveOperationException {
            Class<?> type = Class.forName("dev.deadflow.engine.PopulationRuntime", false, loader);
            return new PopulationHooks(type.getMethod("active"), type.getMethod("save"),
                type.getMethod("identity", IsoZombie.class), type.getMethod("adopt", String.class, IsoZombie.class),
                type.getMethod("virtualize", IsoZombie.class, boolean.class));
        }

        boolean active() throws ReflectiveOperationException {
            return Boolean.TRUE.equals(ready.invoke(null));
        }
    }

    private PopulationAuthority(long world, ZombiePopulationManager manager, PopulationHooks hooks, Path journal) {
        this.world = world;
        this.manager = manager;
        this.hooks = hooks;
        this.journal = journal;
    }

    static synchronized void pluginReady(ClassLoader loader) {
        plugin = loader;
        NativePopulation.requestAuthority(loader != null);
    }

    static synchronized void frame(boolean playerReady, boolean playing, long world, boolean dispatchTick) {
        if (active != null && (!playerReady || active.world != world)) stop();
        if (plugin == null || !playerReady || !playing) return;
        if (attempted != world) {
            String directory = NativeWorld.saveDirectory();
            if (directory == null) return;
            attempted = world;
            start(world, Path.of(directory));
        }
        if (active == null || !dispatchTick) return;
        try {
            active.update();
        } catch (ReflectiveOperationException | RuntimeException | LinkageError failure) {
            System.err.println("Deadflow bridge update stopped: " + failure);
            failure.printStackTrace(System.err);
            stop();
        }
    }

    private static void start(long world, Path directory) {
        ZombiePopulationManager manager = null;
        boolean claimed = false;
        try {
            String admission = NativePopulation.admission(world);
            if (admission == null || !NativeZombies.populationFactoryAvailable())
                throw new IllegalStateException("No transferable native population on this world or save");
            Path journal = directory.resolve("Deadflow").resolve("population.bin");
            var living = nativeLiving();
            if (admission.equals("fresh")) {
                if (!living.isEmpty() || Files.exists(journal) || Files.exists(journal.resolveSibling("population.wal")))
                    throw new IllegalStateException("Native actors or an earlier Deadflow journal already exist in this world");
            } else if (!admission.equals(checkpointText(journal, living.keySet()))) {
                throw new IllegalStateException("The native save roster and Deadflow checkpoint belong to different saves");
            }

            var metadata = IsoWorld.instance.getMetaGrid();
            if (metadata == null || !MapCollisionData.instance.beginWorld(world))
                throw new IllegalStateException("The native density or navigation map is unavailable");

            PopulationHooks hooks = PopulationHooks.read(plugin);
            manager = ZombiePopulationManager.instance;
            manager.init(metadata);
            if (!hooks.active() || !NativePopulation.finishAuthority(world, true))
                throw new IllegalStateException("The original Deadflow population manager did not acquire this world");
            claimed = true;

            for (IsoZombie zombie : living.values()) {
                if (!VirtualZombieManager.instance.removeZombieFromWorld(zombie))
                    throw new IllegalStateException("Could not retire duplicate native actor " + zombie.nativeId());
            }
            active = new PopulationAuthority(world, manager, hooks, journal);
            System.out.println("Deadflow bridge owns the native world population; restored roster entries=" + living.size());
        } catch (ReflectiveOperationException | IOException | RuntimeException | LinkageError failure) {
            System.err.println("Deadflow population handoff failed: " + failure);
            failure.printStackTrace(System.err);
            if (!claimed) NativePopulation.finishAuthority(world, false);
            if (manager != null) manager.stop();
            MapCollisionData.instance.stop();
        }
    }

    private void update() throws ReflectiveOperationException {
        NativeZombies.dispatchPopulationDeaths();
        var player = NativeActors.localPlayer();
        var cell = IsoCell.getInstance();
        if (player == null || cell == null) return;
        ChunkPosition position = ChunkPosition.at(player.x(), player.y());
        if (!position.equals(center) || tick++ % 15 == 0) {
            synchronizeChunks(cell, position);
            center = position;
        }
        manager.updateMain();
    }

    private void synchronizeChunks(IsoCell cell, ChunkPosition position) throws ReflectiveOperationException {
        var living = nativeLiving();
        adoptNewActors(living.values());
        var retired = new HashMap<ChunkPosition, IsoChunk>();
        loaded.forEach((key, old) -> {
            if (cell.getChunk(key.x, key.y) == null) retired.put(key, old);
        });
        if (!retired.isEmpty()) {
            for (IsoZombie zombie : living.values()) {
                if (retired.containsKey(ChunkPosition.at(zombie.getX(), zombie.getY())) &&
                        !Boolean.TRUE.equals(hooks.virtualize.invoke(null, zombie, true)))
                    throw new IllegalStateException("Deadflow could not virtualize native actor " + zombie.nativeId());
            }
            for (Map.Entry<ChunkPosition, IsoChunk> entry : retired.entrySet()) {
                manager.removeChunkFromWorld(entry.getValue());
                loaded.remove(entry.getKey());
            }
        }

        var option = SandboxOptions.instance.getOptionByName("Deadflow.ActivationRadius");
        int tiles = option instanceof SandboxOptions.IntegerSandboxOption setting ? setting.getValue() : 112;
        tiles = Math.max(48, Math.min(512, Integer.getInteger("deadflow.activationRadius", tiles)));
        int radius = (tiles + CHUNK_SIZE - 1) / CHUNK_SIZE + 1;
        for (int y = position.y - radius; y <= position.y + radius; y++) {
            for (int x = position.x - radius; x <= position.x + radius; x++) {
                IsoChunk chunk = cell.getChunk(x, y);
                if (chunk == null) continue;
                if (loaded.put(new ChunkPosition(x, y), chunk) != chunk)
                    manager.addChunkToWorld(chunk);
            }
        }
    }

    private void adoptNewActors(Iterable<IsoZombie> living) throws ReflectiveOperationException {
        for (IsoZombie zombie : living) {
            if (hooks.identity.invoke(null, zombie) == null)
                hooks.adopt.invoke(null, "pzre.bridge", zombie);
        }
    }

    private static Map<Long, IsoZombie> nativeLiving() {
        IsoCell cell = IsoCell.getInstance();
        if (cell == null) throw new IllegalStateException("The live native zombie collection is unavailable");
        var living = new TreeMap<Long, IsoZombie>();
        for (IsoZombie zombie : cell.getZombieList()) {
            if (!zombie.isDead() && !zombie.isReanimatedPlayer())
                living.put(zombie.nativeId(), zombie);
        }
        return living;
    }

    static synchronized String checkpoint(long world) throws ReflectiveOperationException, IOException {
        if (active == null || active.world != world || !active.hooks.active()) return null;
        NativeZombies.dispatchPopulationDeaths();
        Map<Long, IsoZombie> living = nativeLiving();
        active.adoptNewActors(living.values());
        active.hooks.save.invoke(null);
        if (!active.hooks.active()) throw new IOException("Deadflow stopped while saving the live population");
        return checkpointText(active.journal, living.keySet());
    }

    private static String checkpointText(Path journal, Iterable<Long> ids) throws IOException {
        MessageDigest digest;
        try {
            digest = MessageDigest.getInstance("SHA-256");
        } catch (NoSuchAlgorithmException unavailable) {
            throw new IllegalStateException("SHA-256 is required for a native Deadflow save", unavailable);
        }
        try (var input = new DigestInputStream(Files.newInputStream(journal), digest)) {
            byte[] buffer = new byte[64 * 1024];
            while (input.read(buffer) != -1) { /* Hash the durable population checkpoint. */ }
        }
        var text = new StringBuilder(CHECKPOINT_FORMAT).append('\n').append(HexFormat.of().formatHex(digest.digest()));
        for (long id : ids) text.append('\n').append(id);
        if (text.length() > 1024 * 1024) throw new IOException("Native Deadflow save roster exceeds the receipt size");
        return text.toString();
    }

    static synchronized void stop() {
        var previous = active;
        active = null;
        if (previous == null) return;
        try {
            previous.manager.stop();
        } catch (RuntimeException | LinkageError failure) {
            System.err.println("Deadflow population authority did not stop: " + failure);
        } finally {
            MapCollisionData.instance.stop();
        }
    }
}
