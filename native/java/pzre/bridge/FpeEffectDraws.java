package pzre.bridge;

import java.lang.reflect.Field;
import java.util.ArrayList;
import java.util.EnumMap;
import java.util.List;
import org.joml.Matrix4f;
import pzre.bridge.FpeVulkanPacket.Batch;
import pzre.bridge.FpeVulkanPacket.Mode;
import zombie.core.textures.Texture;

/** Reads the vertices from the pinned FPE drawers before their pools reclaim them. */
final class FpeEffectDraws {
    private static final String PREFIX = "com.fadedmods.evolution.rendering.perspective.";
    private static final String IMPACT_DRAWER = "com.fadedmods.evolution.effects.ImpactDraw$Snapshot";
    private static final int STRIDE = FpeVulkanPacket.COLORED_VERTEX_FLOATS;
    private final EnumMap<Kind, Field[]> layouts = new EnumMap<>(Kind.class);

    private enum Kind { TRACERS, FIREARM, TRAILS, IMPACT }

    static boolean owns(Object drawer, ClassLoader loader) {
        return drawer.getClass().getClassLoader() == loader && kind(drawer.getClass()) != null;
    }

    private static Kind kind(Class<?> type) {
        return switch (type.getName()) {
            case PREFIX + "PerspectiveTracers$Batch" -> Kind.TRACERS;
            case PREFIX + "PerspectiveFirearmVisuals$Batch" -> Kind.FIREARM;
            case PREFIX + "PerspectiveWinterTrails$Batch" -> Kind.TRAILS;
            case IMPACT_DRAWER -> Kind.IMPACT;
            default -> null;
        };
    }

    List<Batch> read(Object drawer, Object camera, Matrix4f matrix) throws ReflectiveOperationException {
        Kind kind = kind(drawer.getClass());
        if (kind == null) return List.of();
        Field[] fields = layout(kind, drawer.getClass());
        var batches = new ArrayList<Batch>();
        switch (kind) {
            case TRACERS -> {
                if (fields[2].get(drawer) == camera)
                    tracers(batches, (float[]) fields[0].get(drawer), fields[1].getInt(drawer));
            }
            case FIREARM -> {
                if (sameProjection(matrix, fields[4].get(drawer)))
                    firearm(batches, (float[]) fields[0].get(drawer), fields[1].getInt(drawer),
                            fields[2].getInt(drawer), (Texture) fields[3].get(drawer));
            }
            case TRAILS -> {
                if (fields[2].get(drawer) == camera)
                    trails(batches, (Object[]) fields[0].get(drawer), fields[1].getFloat(drawer));
            }
            case IMPACT -> {
                if (sameProjection(matrix, fields[5].get(drawer)))
                    impacts(batches, (float[]) fields[0].get(drawer), fields[1].getInt(drawer),
                            (Texture[]) fields[2].get(drawer), (int[]) fields[3].get(drawer),
                            fields[4].getInt(drawer));
            }
        }
        return List.copyOf(batches);
    }

    private Field[] layout(Kind kind, Class<?> type) throws ReflectiveOperationException {
        Field[] current = layouts.get(kind);
        if (current != null) return current;
        String[] names = switch (kind) {
            case TRACERS -> new String[]{"vertices", "size", "frame"};
            case FIREARM -> new String[]{"data", "used", "solids", "smokeAtlas", "matrix"};
            case TRAILS -> new String[]{"pages", "light", "frame"};
            case IMPACT -> new String[]{"vertices", "position", "group", "ends", "groups", "matrix"};
        };
        Field[] fields = fields(type, names);
        layouts.put(kind, fields);
        return fields;
    }

    private static Field[] fields(Class<?> type, String... names) throws ReflectiveOperationException {
        Field[] fields = new Field[names.length];
        for (int i = 0; i < names.length; i++) fields[i] = FpeStockGeometry.field(type, names[i]);
        return fields;
    }

    private static boolean sameProjection(Matrix4f expected, Object actual) {
        return expected != null && actual instanceof Matrix4f matrix && expected.equals(matrix, 0.0001f);
    }

    private static void tracers(List<Batch> batches, float[] data, int used) {
        final int stride = 7;
        int count = count(data, used, stride, 2);
        if (count == 0) return;
        float[] stream = new float[count * STRIDE];
        for (int i = 0; i < count; i++) {
            int offset = i * stride;
            int write = i * STRIDE;
            System.arraycopy(data, offset, stream, write, 3);
            System.arraycopy(data, offset + 3, stream, write + 5, 4);
        }
        batches.add(Batch.effect(null, Mode.TRACER_LINES, stream));
    }

    private static void firearm(List<Batch> batches, float[] data, int used, int solids, Texture smokeAtlas) {
        int count = count(data, used, STRIDE, 3);
        if (solids < 0 || solids > count || solids % 3 != 0)
            throw new IllegalArgumentException("Invalid FPE casing draw");
        if (solids > 0) {
            var stream = java.util.Arrays.copyOf(data, STRIDE * solids);
            for (int i = 0; i < stream.length; i += STRIDE) {
                stream[i + 3] = 0;
                stream[i + 4] = 0;
            }
            batches.add(Batch.effect(null, Mode.EFFECT_OPAQUE, stream));
        }
        if (count == solids) return;
        boolean textured = ready(smokeAtlas);
        float[] smoke = java.util.Arrays.copyOfRange(data, solids * STRIDE, used);
        for (int i = 0; i < smoke.length; i += STRIDE) {
            float u = smoke[i + 3], v = smoke[i + 4];
            if (!Float.isFinite(u) || !Float.isFinite(v) || u < 0 || v < 0 || u >= 16 || v >= 8)
                throw new IllegalArgumentException("Invalid FPE smoke frame");
            int column = (int) (u * 0.5f), row = (int) (v * 0.5f);
            float localU = u - column * 2, localV = v - row * 2;
            smoke[i + 3] = textured ? lerp(smokeAtlas.getXStart(), smokeAtlas.getXEnd(), (column + localU) / 8) : localU;
            smoke[i + 4] = textured ? lerp(smokeAtlas.getYStart(), smokeAtlas.getYEnd(), (row + localV) / 4) : localV;
        }
        batches.add(Batch.effect(textured ? smokeAtlas : null,
                textured ? Mode.SMOKE_TEXTURE : Mode.SMOKE_PROCEDURAL, smoke));
    }

    private Field[] trailPage;

    private void trails(List<Batch> batches, Object[] pages, float light) throws ReflectiveOperationException {
        if (pages == null) return;
        for (Object page : pages) {
            if (page == null) continue;
            if (trailPage == null) trailPage = fields(page.getClass(), "texture", "vertices", "size");
            int used = trailPage[2].getInt(page);
            if (used == 0) continue;
            Texture texture = (Texture) trailPage[0].get(page);
            if (!ready(texture)) continue;
            float[] data = (float[]) trailPage[1].get(page);
            int count = count(data, used, 6, 3);
            float[] stream = new float[count * STRIDE];
            for (int i = 0; i < count; i++) {
                int source = i * 6, dest = i * STRIDE;
                System.arraycopy(data, source, stream, dest, 5);
                tint(stream, dest, light, light, light, data[source + 5]);
            }
            batches.add(Batch.effect(texture, Mode.EFFECT_BLEND, stream));
        }
    }

    private static void impacts(List<Batch> batches, float[] data, int used, Texture[] textures, int[] ends, int groups) {
        final int stride = 8;
        int count = count(data, used, stride, 3);
        if (groups < 0 || groups > textures.length || groups > ends.length)
            throw new IllegalArgumentException("Invalid FPE impact groups");
        int start = 0;
        for (int group = 0; group < groups; group++) {
            int limit = ends[group];
            if (limit < start || limit > count || (limit - start) % 3 != 0)
                throw new IllegalArgumentException("Invalid FPE impact geometry");
            Texture texture = textures[group];
            if (ready(texture)) {
                while (start < limit) {
                    int run = start + 3;
                    Mode mode = impactMode(data[start * stride + 6]);
                    while (run < limit && impactMode(data[run * stride + 6]) == mode) run += 3;
                    float[] stream = new float[(run - start) * STRIDE];
                    for (int i = start; i < run; i++) {
                        int source = i * stride, dest = (i - start) * STRIDE;
                        System.arraycopy(data, source, stream, dest, 5);
                        float material = data[source + 6], light = data[source + 7], alpha = data[source + 5];
                        if (material >= 3) {
                            float wetness = (material - 3) * 2;
                            tint(stream, dest, lerp(0.60f, 0.97f, wetness) * light,
                                    lerp(0.80f, 1f, wetness) * light, lerp(0.69f, 1f, wetness) * light, alpha);
                        } else {
                            tint(stream, dest, light, light, light, alpha);
                        }
                    }
                    batches.add(Batch.effect(mode == Mode.IMPACT_TEXTURE ? texture : null, mode, stream));
                    start = run;
                }
            }
            start = limit;
        }
        if (start != count) throw new IllegalArgumentException("FPE impact vertices without a material");
    }

    private static Mode impactMode(float material) {
        return material < 0.5f || material >= 3f ? Mode.IMPACT_TEXTURE :
                material < 1.5f ? Mode.IMPACT_SOFT : Mode.IMPACT_DROPLET;
    }

    private static int count(float[] data, int used, int stride, int primitive) {
        if (data == null || used < 0 || used > data.length || used % (stride * primitive) != 0)
            throw new IllegalArgumentException("Invalid FPE effect vertex buffer");
        return used / stride;
    }

    private static void tint(float[] vertices, int at, float red, float green, float blue, float alpha) {
        vertices[at + 5] = red;
        vertices[at + 6] = green;
        vertices[at + 7] = blue;
        vertices[at + 8] = alpha;
    }

    private static boolean ready(Texture texture) { return texture != null && texture.isReady() && !texture.isDestroyed(); }
    private static float lerp(float a, float b, float t) { return a + (b - a) * t; }
}
