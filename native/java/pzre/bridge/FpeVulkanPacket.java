package pzre.bridge;

import java.util.ArrayList;
import java.util.Arrays;
import java.util.Comparator;
import java.util.EnumMap;
import java.util.IdentityHashMap;
import java.util.List;
import java.util.Objects;
import zombie.core.textures.Texture;
import zombie.core.textures.TextureID;

/** Collects texture-backed world draws for a single FPE camera and native town frame. */
public final class FpeVulkanPacket {
    public enum Channel {
        TERRAIN(1), ACTORS(2), TRANSLUCENT_SCENERY(4), WORLD_EFFECTS(8);

        private final int mask;
        Channel(int mask) { this.mask = mask; }
    }

    public enum Mode {
        OPAQUE(false), CUTOUT(false), BLEND(true), EFFECT_OPAQUE(false), EFFECT_BLEND(true),
        TRACER_LINES(true), SMOKE_TEXTURE(true), SMOKE_PROCEDURAL(true),
        IMPACT_TEXTURE(true), IMPACT_SOFT(true), IMPACT_DROPLET(true), PROP_CUTOUT(false);

        private final boolean blended;
        Mode(boolean blended) { this.blended = blended; }
        private int primitiveSize() { return this == TRACER_LINES ? 2 : 3; }
    }

    public static final int VERTEX_FLOATS = 7;
    static final int COLORED_VERTEX_FLOATS = 9;
    public static final int MAX_VERTICES = 2_000_000;
    private static final int MAX_DRAWS = 8192;
    private static final int COMPLETE = 15;
    private static final int NATIVE_ACTORS = COMPLETE ^ 2;

    /** World X, elevation, world Y, atlas U and V, shade, and opacity. */
    public static final class Batch {
        private final TextureID texture;
        private final Mode mode;
        private final float[] vertices;
        private final int stride;

        private Batch(TextureID texture, Mode mode, float[] vertices, int stride, boolean copy) {
            this.texture = texture;
            this.mode = Objects.requireNonNull(mode, "mode");
            this.vertices = copy ? vertices.clone() : vertices;
            this.stride = stride;
            if (vertices.length == 0 || vertices.length % (stride * mode.primitiveSize()) != 0 ||
                    vertices.length / stride > MAX_VERTICES)
                throw new IllegalArgumentException("FPE draw needs a whole, bounded primitive stream");
        }

        public static Batch textured(Texture texture, Mode mode, float[] vertices) {
            Objects.requireNonNull(texture, "texture");
            return new Batch(Objects.requireNonNull(texture.getTextureId(), "texture page"), mode, vertices, VERTEX_FLOATS, true);
        }

        public static Batch untextured(Mode mode, float[] vertices) {
            return new Batch(null, mode, vertices, VERTEX_FLOATS, true);
        }

        static Batch take(Texture texture, Mode mode, float[] vertices) {
            return new Batch(Objects.requireNonNull(texture.getTextureId(), "texture page"), mode, vertices, VERTEX_FLOATS, false);
        }

        /** World position, atlas UV and straight RGBA tint. The caller transfers the vertex array. */
        static Batch effect(Texture texture, Mode mode, float[] vertices) {
            TextureID page = texture == null ? null : Objects.requireNonNull(texture.getTextureId(), "texture page");
            return new Batch(page, mode, vertices, COLORED_VERTEX_FLOATS, false);
        }

        public int vertexCount() { return vertices.length / stride; }
    }

    private record Source(List<Batch> geometry, boolean complete) {}
    private record Triangle(Batch batch, int offset, float depth) {}
    record ActorTerrain(int x, int y, int side, float[] heights) {}

    static final class Materials {
        private final IdentityHashMap<TextureID, Integer> keys = new IdentityHashMap<>();
        private long world;

        void retire(long revision) {
            if (world == revision) {
                keys.clear();
                world = 0;
            }
        }

        int resolve(long revision, TextureID texture) {
            if (texture == null) return -1;
            int atlas = texture.forkPageId();
            if (atlas >= 0) return atlas;
            if (world != revision) {
                world = revision;
                keys.clear();
            }
            Integer previous = keys.get(texture);
            if (previous != null) return previous;
            if (keys.size() >= 256) return Integer.MAX_VALUE;
            int width = texture.atlasWidth(), height = texture.atlasHeight();
            if (width <= 0 || height <= 0 || width > 4096 || height > 4096) return Integer.MAX_VALUE;

            var storage = texture.getData();
            if (storage == null) return Integer.MAX_VALUE;
            try {
                var source = storage.getBuffer().duplicate();
                int length = width * height * 4;
                if (source.remaining() != length) return Integer.MAX_VALUE;
                byte[] pixels = new byte[length];
                source.get(pixels);
                int key = -2 - keys.size();
                if (!NativePerspective.uploadTexture(revision, key, width, height, pixels))
                    return Integer.MAX_VALUE;
                keys.put(texture, key);
                return key;
            } finally {
                storage.dispose();
            }
        }
    }

    private final long world;
    private final int width;
    private final int height;
    private final float[] camera;
    private final EnumMap<Channel, Source> sources = new EnumMap<>(Channel.class);
    private ActorTerrain actorTerrain;

    FpeVulkanPacket(long world, int width, int height, float[] camera) {
        if (world <= 0 || width <= 0 || height <= 0 || !orthographic(camera))
            throw new IllegalArgumentException("FPE draw needs the active orthographic viewport");
        this.world = world;
        this.width = width;
        this.height = height;
        this.camera = camera.clone();
    }

    /**
     * A channel is complete only when its capture owns every visible draw in this viewport, including
     * exact material behavior. An intentionally empty channel still needs an authoritative capture.
     */
    void source(Channel channel, List<Batch> batches, boolean complete) {
        sources.put(Objects.requireNonNull(channel, "channel"), new Source(List.copyOf(batches), complete));
    }

    void partialSource(Channel channel, List<Batch> batches) {
        sources.putIfAbsent(channel, new Source(List.copyOf(batches), false));
    }

    void actorTerrain(ActorTerrain terrain) { actorTerrain = terrain; }

    static boolean orthographic(float[] camera) {
        if (camera == null || camera.length != 28 || camera[3] != 0 || camera[7] != 0 ||
                camera[11] != 0 || camera[15] != 1) return false;
        for (float value : camera)
            if (!Float.isFinite(value)) return false;
        return true;
    }

    boolean matches(int width, int height, float[] camera) {
        return this.width == width && this.height == height && Arrays.equals(this.camera, camera);
    }

    boolean canReuse(FpeVulkanPacket previous) {
        return previous != null && world == previous.world && width == previous.width && height == previous.height &&
                camera[2] == previous.camera[2] && camera[6] == previous.camera[6] && camera[10] == previous.camera[10] &&
                Objects.equals(actorTerrain, previous.actorTerrain) && sources.equals(previous.sources);
    }

    boolean submitCamera(long revision) {
        return NativePerspective.submit(world, revision, camera);
    }

    boolean submit(long revision, Materials materials) {
        int coverage = 0;
        for (var entry : sources.entrySet()) {
            if (entry.getValue().complete) coverage |= entry.getKey().mask;
        }
        boolean nativeActors = coverage == NATIVE_ACTORS && actorTerrain != null;
        if (!nativeActors && coverage != COMPLETE) return false;
        long vertexCount = 0;
        for (var entry : sources.entrySet()) {
            if (nativeActors && entry.getKey() == Channel.ACTORS) continue;
            for (Batch batch : entry.getValue().geometry) vertexCount += batch.vertexCount();
        }
        if (vertexCount == 0 || vertexCount > MAX_VERTICES) return false;

        var output = new Rows((int) vertexCount * COLORED_VERTEX_FLOATS);
        var translucent = new ArrayList<Triangle>();
        var effects = new ArrayList<Batch>();
        for (var entry : sources.entrySet()) {
            if (nativeActors && entry.getKey() == Channel.ACTORS) continue;
            var source = entry.getValue();
            for (Batch batch : source.geometry) {
                if (batch.mode == Mode.BLEND) {
                    for (int at = 0; at < batch.vertices.length; at += 3 * batch.stride)
                        translucent.add(new Triangle(batch, at, depth(batch.vertices, at, batch.stride)));
                } else if (batch.mode.blended) {
                    effects.add(batch);
                } else if (!output.append(batch, 0, batch.vertices.length, materials)) {
                    return false;
                }
            }
        }
        translucent.sort(Comparator.comparingDouble(Triangle::depth).reversed());
        for (Triangle triangle : translucent) {
            if (!output.append(triangle.batch, triangle.offset, 3 * triangle.batch.stride, materials))
                return false;
        }
        for (Batch effect : effects) {
            if (!output.append(effect, 0, effect.vertices.length, materials))
                return false;
        }
        if (!NativePerspective.uploadColoredScene(world, revision, width, height, coverage, output.vertices,
                Arrays.copyOf(output.draws, output.drawFloats))) return false;
        return (!nativeActors || NativePerspective.uploadActorTerrain(world, revision, actorTerrain.x,
                actorTerrain.y, actorTerrain.side, actorTerrain.heights)) && submitCamera(revision);
    }

    private float depth(float[] vertices, int at, int stride) {
        float x = (vertices[at] + vertices[at + stride] + vertices[at + 2 * stride]) / 3 - camera[16];
        float y = (vertices[at + 1] + vertices[at + 1 + stride] + vertices[at + 1 + 2 * stride]) / 3 - camera[17];
        float z = (vertices[at + 2] + vertices[at + 2 + stride] + vertices[at + 2 + 2 * stride]) / 3 - camera[18];
        return camera[2] * x + camera[6] * y + camera[10] * z + camera[14];
    }

    private final class Rows {
        private final float[] vertices;
        private final int[] draws = new int[MAX_DRAWS * 4];
        private int vertexFloats;
        private int drawFloats;

        Rows(int vertices) { this.vertices = new float[vertices]; }

        boolean append(Batch batch, int offset, int count, Materials materials) {
            int texture = materials.resolve(world, batch.texture);
            if (texture == Integer.MAX_VALUE) return false;
            int lastDraw = drawFloats - 4, mode = batch.mode.ordinal();
            int verticesInDraw = count / batch.stride;
            if (lastDraw >= 0 && draws[lastDraw] == texture && draws[lastDraw + 3] == mode) {
                draws[lastDraw + 2] += verticesInDraw;
            } else {
                if (drawFloats == draws.length) return false;
                draws[drawFloats++] = texture;
                draws[drawFloats++] = vertexFloats / COLORED_VERTEX_FLOATS;
                draws[drawFloats++] = verticesInDraw;
                draws[drawFloats++] = mode;
            }
            if (batch.stride == COLORED_VERTEX_FLOATS) {
                System.arraycopy(batch.vertices, offset, vertices, vertexFloats, count);
                vertexFloats += count;
            } else {
                for (int source = offset; source < offset + count; source += batch.stride) {
                    System.arraycopy(batch.vertices, source, vertices, vertexFloats, 5);
                    Arrays.fill(vertices, vertexFloats + 5, vertexFloats + 8, batch.vertices[source + 5]);
                    vertices[vertexFloats + 8] = batch.vertices[source + 6];
                    vertexFloats += COLORED_VERTEX_FLOATS;
                }
            }
            return true;
        }
    }
}
