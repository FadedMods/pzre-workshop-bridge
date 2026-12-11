package pzre.bridge;

import com.fadedmods.fjl.api.FJLLogger;
import com.fadedmods.fjl.api.FJLServices;
import java.lang.reflect.Field;
import java.lang.reflect.Method;
import java.lang.reflect.Proxy;
import java.util.ArrayList;
import java.util.BitSet;
import java.util.List;
import java.util.Map;
import org.joml.Matrix4f;
import zombie.iso.IsoCell;

/** Connects FPE's existing renderer service to the fork frame without claiming coverage for partial captures. */
public final class FpeVulkanBridge {
    private static final ThreadLocal<Frame> FRAME = new ThreadLocal<>();
    private static volatile Binding binding;

    private FpeVulkanBridge() {}

    public static synchronized boolean attach(FJLServices services, ClassLoader loader, FJLLogger log) {
        if (binding != null) return binding.loader == loader;
        try {
            Class<?> hostType = FpeStockGeometry.support(loader, "PerspectiveVulkanBackend$Host");
            Object host = services.get(hostType).orElse(null);
            if (host == null || !NativePerspective.available()) return false;
            var candidate = new Binding(loader, log, host);
            if (!(boolean) candidate.attach.invoke(host, candidate.proxy)) return false;
            binding = candidate;
            return true;
        } catch (ClassNotFoundException absent) {
            return false;
        } catch (ReflectiveOperationException | RuntimeException | LinkageError failure) {
            log.warn("Could not attach the fork FPE Vulkan capture", failure);
            return false;
        }
    }

    public static synchronized void detach(ClassLoader loader) {
        Binding owner = binding;
        if (owner == null || owner.loader != loader) return;
        binding = null;
        owner.retireWorld(owner.world);
        try {
            owner.detach.invoke(owner.host, owner.proxy);
        } catch (ReflectiveOperationException | RuntimeException | LinkageError failure) {
            owner.warn(failure);
        }
    }

    public static void beginFrame(long world) {
        Frame active = FRAME.get();
        if (active != null) {
            ++active.depth;
            active.ambiguous = true;
            return;
        }
        Binding owner = binding;
        if (owner == null || world <= 0) return;
        owner.enterWorld(world);
        FRAME.set(new Frame(owner, world));
    }

    public static void endFrame() {
        Frame active = FRAME.get();
        if (active == null || --active.depth > 0) return;
        FRAME.remove();
        if (active.owner != binding || active.owner.world != active.world) return;
        boolean submitted = false;
        try {
            if (!active.ambiguous && active.packet != null) {
                if (!active.effects.isEmpty())
                    active.packet.partialSource(FpeVulkanPacket.Channel.WORLD_EFFECTS, active.effects);
                submitted = active.owner.submit(active.world, active.packet);
            }
        } catch (RuntimeException | LinkageError failure) {
            active.owner.warn(failure);
        }
        if (active.parts != null || submitted) {
            var parts = active.parts;
            active.owner.diagnostics = Map.of("attached", true, "staged", submitted,
                    "terrainBatches", parts == null ? 0 : parts.terrain().size(),
                    "translucentBatches", parts == null ? 0 : parts.translucent().size(),
                    "effectsBatches", active.effects.size(),
                    "unmapped", parts == null ? List.of() : parts.missing().stream().map(Enum::name).toList());
        }
    }

    public static void retire(long world) {
        Binding owner = binding;
        if (owner != null) owner.retireWorld(world);
        else if (world > 0) NativePerspective.retire(world);
    }

    /**
     * Observes the original FPE drawer's CPU inputs. A successful capture does not mean any part was rendered.
     * The caller still owns the GenericDrawer's execution policy.
     */
    public static boolean captureWorldDrawer(Object drawer) {
        Frame active = FRAME.get();
        if (active == null || drawer == null) return false;
        Binding owner = active.owner;
        if (drawer.getClass() == owner.endWorld && active.worldDrawerCaptured) {
            active.worldDrawerCaptured = false;
            return true;
        }
        if (drawer.getClass() != owner.beginWorld) return false;
        try {
            if (owner.drawerFixedCamera.get(drawer) != null) return false;
            Object plan = owner.drawerPortals.get(drawer);
            active.worldDrawerCaptured = captureStockMesh(owner.drawerMesh.get(drawer), owner.drawerFrame.get(drawer),
                    owner.drawerWeather.get(drawer), plan == null ? null : (BitSet) owner.portalFallback.invoke(plan));
            return active.worldDrawerCaptured;
        } catch (ReflectiveOperationException | RuntimeException | LinkageError failure) {
            owner.warn(failure);
            return false;
        }
    }

    /** Takes ownership of the effect drawer while the current camera matches its real CPU geometry. */
    public static boolean captureEffectDrawer(Object drawer) {
        Frame active = FRAME.get();
        if (active == null || active.packet == null || active.camera == null || active.ambiguous || drawer == null) return false;
        try {
            List<FpeVulkanPacket.Batch> batches;
            if (FpeEffectDraws.owns(drawer, active.owner.loader))
                batches = active.owner.effectDraws.read(drawer, active.camera, active.effectMatrix);
            else if (FpeObjectDraws.owns(drawer, active.owner.loader))
                batches = active.owner.objectDraws().read(drawer, active.camera);
            else return false;
            if (batches.isEmpty()) return false;
            active.effects.addAll(batches);
            return true;
        } catch (ReflectiveOperationException | RuntimeException | LinkageError failure) {
            active.owner.warn(failure);
            return false;
        }
    }

    /** Admits original PerspectiveScene.capture output paired with its exact FPE camera and weather. */
    public static boolean captureStockMesh(Object mesh, Object camera, Object weather, BitSet portalFallbacks) {
        Frame active = FRAME.get();
        if (active == null || mesh == null) return false;
        try {
            var view = active.owner.geometry.viewFromDrawer(camera, weather);
            if (view == null || !active.view(view.width(), view.height(), view.camera())) return false;
            active.effectCamera(camera);
            active.stock(active.owner.geometry.worldMesh(mesh, view, portalFallbacks, active.owner.geometry.legacyLighting()));
            return true;
        } catch (ReflectiveOperationException | RuntimeException | LinkageError failure) {
            active.owner.warn(failure);
            return false;
        }
    }

    /**
     * Captures the original CPU scenery when the original FPE camera has selected ISO3D.
     * Call only if the stock producer did not already publish this frame.
     */
    public static boolean captureCpuScenery(IsoCell cell) {
        Frame active = FRAME.get();
        if (active == null || active.parts != null || active.ambiguous ||
                !Boolean.getBoolean("fpe.perspective.enabled")) return false;
        try {
            var source = active.owner.cpuScenery();
            var scene = source.capture(cell);
            if (scene == null || !captureStockMesh(scene.mesh(), scene.camera(), scene.weather(), null)) return false;
            active.owner.cpuEffects().submit(cell, scene, active.owner::warn);
            return true;
        } catch (ReflectiveOperationException | RuntimeException | LinkageError failure) {
            active.owner.warn(failure);
            return false;
        }
    }

    public record StockBatches(List<FpeVulkanPacket.Batch> terrain, List<FpeVulkanPacket.Batch> translucent) {}

    /** Gives material and actor adapters the real compatible stock batches captured in this frame. */
    public static StockBatches stockBatches() {
        Frame active = FRAME.get();
        var parts = active == null ? null : active.parts;
        return parts == null ? new StockBatches(List.of(), List.of()) : new StockBatches(parts.terrain(), parts.translucent());
    }

    /**
     * Adds a source for the exact active viewport. The source may mark itself complete only when it has
     * captured every visible drawable and its material for that channel. JNI submission needs all channels.
     */
    public static boolean contribute(FpeVulkanPacket.Channel channel, int width, int height, float[] camera,
                                     List<FpeVulkanPacket.Batch> batches, boolean complete) {
        Frame active = FRAME.get();
        if (active == null || !active.view(width, height, camera)) return false;
        active.packet.source(channel, batches, complete);
        return true;
    }

    /** Adds a source with the exact camera already captured from FPE in this frame. */
    public static boolean contribute(FpeVulkanPacket.Channel channel, List<FpeVulkanPacket.Batch> batches,
                                     boolean complete) {
        Frame active = FRAME.get();
        if (active == null || active.ambiguous || active.packet == null || active.owner.world != active.world) return false;
        active.packet.source(channel, batches, complete);
        return true;
    }

    private static final class Frame {
        private final Binding owner;
        private final long world;
        private int depth = 1;
        private boolean ambiguous;
        private FpeVulkanPacket packet;
        private FpeStockGeometry.Parts parts;
        private boolean worldDrawerCaptured;
        private Object camera;
        private Matrix4f effectMatrix;
        private final ArrayList<FpeVulkanPacket.Batch> effects = new ArrayList<>();

        Frame(Binding owner, long world) {
            this.owner = owner;
            this.world = world;
        }

        boolean view(int width, int height, float[] camera) {
            if (ambiguous || owner.world != world || width <= 0 || height <= 0 || !FpeVulkanPacket.orthographic(camera))
                return false;
            if (packet == null) {
                packet = new FpeVulkanPacket(world, width, height, camera);
                return true;
            }
            if (packet.matches(width, height, camera)) return true;
            ambiguous = true;
            return false;
        }

        void stock(FpeStockGeometry.Parts stock) {
            parts = stock;
            if (packet != null) {
                if (stock.missing().isEmpty()) {
                    packet.source(FpeVulkanPacket.Channel.TERRAIN, stock.terrain(), true);
                    packet.source(FpeVulkanPacket.Channel.TRANSLUCENT_SCENERY, stock.translucent(), true);
                } else {
                    packet.partialSource(FpeVulkanPacket.Channel.TERRAIN, stock.terrain());
                    packet.partialSource(FpeVulkanPacket.Channel.TRANSLUCENT_SCENERY, stock.translucent());
                }
            }
        }

        void effectCamera(Object camera) throws ReflectiveOperationException {
            if (this.camera != camera) {
                effectMatrix = owner.geometry.projectionForEffects(camera);
                packet.actorTerrain(owner.geometry.actorTerrain(camera));
                this.camera = camera;
            }
        }
    }

    private static final class Binding {
        private final ClassLoader loader;
        private final FJLLogger log;
        private final Object host;
        private final Object proxy;
        private final Method attach;
        private final Method detach;
        private final FpeStockGeometry geometry;
        private final FpeEffectDraws effectDraws = new FpeEffectDraws();
        private final Object emptyCoverage;
        private final Method currentCamera;
        private final Field readyMesh;
        private final Field readyScene;
        private final Class<?> beginWorld;
        private final Class<?> endWorld;
        private final Field drawerMesh;
        private final Field drawerFrame;
        private final Field drawerWeather;
        private final Field drawerPortals;
        private final Field drawerFixedCamera;
        private final Method portalFallback;
        private final FpeVulkanPacket.Materials materials = new FpeVulkanPacket.Materials();
        private volatile Map<String, Object> diagnostics = Map.of("attached", true, "staged", false);
        private volatile long world;
        private long revision;
        private long lastRevision;
        private FpeVulkanPacket lastPacket;
        private FpeStockSceneSource cpuScenery;
        private FpeCpuEffectSource cpuEffects;
        private FpeObjectDraws objectDraws;
        private boolean warned;

        Binding(ClassLoader loader, FJLLogger log, Object host) throws ReflectiveOperationException {
            this.loader = loader;
            this.log = log;
            this.host = host;
            Class<?> backend = FpeStockGeometry.support(loader, "PerspectiveVulkanBackend");
            if (backend.getField("ABI").getInt(null) != 2 ||
                    backend.getField("VERTEX_FLOATS").getInt(null) != FpeVulkanPacket.VERTEX_FLOATS ||
                    backend.getField("FRAME_FLOATS").getInt(null) != 28) {
                throw new ReflectiveOperationException("Unsupported FPE Vulkan renderer ABI");
            }
            Class<?> hostType = FpeStockGeometry.support(loader, "PerspectiveVulkanBackend$Host");
            attach = hostType.getMethod("attach", backend);
            detach = hostType.getMethod("detach", backend);
            var coverage = FpeStockGeometry.support(loader, "PerspectiveVulkanBackend$Coverage");
            emptyCoverage = coverage.getConstructor(BitSet.class, Map.class).newInstance(new BitSet(), Map.of());
            geometry = new FpeStockGeometry(loader);
            currentCamera = FpeStockGeometry.accessor(FpeStockGeometry.support(loader, "PerspectiveCamera"), "currentFrame");
            Class<?> vulkan = FpeStockGeometry.support(loader, "PerspectiveVulkan");
            readyMesh = FpeStockGeometry.field(vulkan, "readyMesh");
            readyScene = FpeStockGeometry.field(vulkan, "readyScene");
            beginWorld = FpeStockGeometry.support(loader, "PerspectiveWorld$BeginWorld");
            endWorld = FpeStockGeometry.support(loader, "PerspectiveWorld$EndWorld");
            drawerMesh = FpeStockGeometry.field(beginWorld, "mesh");
            drawerFrame = FpeStockGeometry.field(beginWorld, "frame");
            drawerWeather = FpeStockGeometry.field(beginWorld, "weather");
            drawerPortals = FpeStockGeometry.field(beginWorld, "portals");
            drawerFixedCamera = FpeStockGeometry.field(beginWorld, "fixedCamera");
            portalFallback = FpeStockGeometry.accessor(FpeStockGeometry.support(loader, "PerspectiveDoorArt$Plan"), "fallback");
            proxy = Proxy.newProxyInstance(backend.getClassLoader(), new Class<?>[] {backend}, this::invoke);
        }

        private Object invoke(Object self, Method method, Object[] args) {
            return switch (method.getName()) {
                case "abi" -> 2;
                case "available" -> {
                    Frame active = FRAME.get();
                    yield active != null && active.owner == this && !active.ambiguous && world == active.world;
                }
                case "draw" -> {
                    observe(args[0], (float[]) args[1]);
                    yield emptyCoverage;
                }
                case "releaseWorld" -> {
                    retireWorld(world);
                    yield null;
                }
                case "diagnostics" -> diagnostics;
                case "equals" -> self == args[0];
                case "hashCode" -> System.identityHashCode(self);
                case "toString" -> "PZ: RE FPE Vulkan capture";
                default -> throw new UnsupportedOperationException(method.toString());
            };
        }

        private void observe(Object scene, float[] camera) {
            Frame active = FRAME.get();
            if (active == null || active.owner != this || active.parts != null || scene == null ||
                    !FpeVulkanPacket.orthographic(camera)) return;
            try {
                Object frame = currentCamera.invoke(null);
                var view = geometry.viewFromHost(frame, camera);
                Object mesh = readyScene.get(null) == scene ? readyMesh.get(null) : null;
                if (view != null && active.view(view.width(), view.height(), view.camera()) && mesh != null) {
                    active.effectCamera(frame);
                    active.stock(geometry.worldMesh(mesh, view, null, true));
                } else {
                    active.stock(geometry.opaqueSubsets(scene, camera));
                }
            } catch (ReflectiveOperationException | RuntimeException | LinkageError failure) {
                warn(failure);
            }
        }

        private synchronized void enterWorld(long world) {
            if (this.world == world) return;
            retireWorld(this.world);
            this.world = world;
        }

        private synchronized void retireWorld(long world) {
            if (world <= 0 || this.world != world) return;
            this.world = 0;
            materials.retire(world);
            geometry.retire();
            lastPacket = null;
            NativePerspective.retire(world);
        }

        private synchronized boolean submit(long world, FpeVulkanPacket packet) {
            if (this.world != world) return false;
            if (packet.canReuse(lastPacket) && packet.submitCamera(lastRevision)) return true;
            long changed = ++revision;
            if (!packet.submit(changed, materials)) return false;
            lastPacket = packet;
            lastRevision = changed;
            return true;
        }

        private FpeStockSceneSource cpuScenery() throws ReflectiveOperationException {
            if (cpuScenery == null) cpuScenery = new FpeStockSceneSource(loader);
            return cpuScenery;
        }

        private FpeCpuEffectSource cpuEffects() throws ReflectiveOperationException {
            if (cpuEffects == null) cpuEffects = new FpeCpuEffectSource(loader);
            return cpuEffects;
        }

        private FpeObjectDraws objectDraws() throws ReflectiveOperationException {
            if (objectDraws == null) objectDraws = new FpeObjectDraws(loader);
            return objectDraws;
        }

        private synchronized void warn(Throwable failure) {
            if (warned) return;
            warned = true;
            log.warn("The current FPE frame could not be captured", failure);
        }
    }
}
