package pzre.bridge;

import java.lang.reflect.Field;
import java.lang.reflect.Method;
import java.util.ArrayList;
import java.util.Arrays;
import java.util.BitSet;
import java.util.EnumSet;
import java.util.List;
import java.util.Objects;
import org.joml.Matrix4f;
import org.joml.Vector3f;
import zombie.core.textures.Texture;

/** Reads the installed FPE Geometry inputs before the stock OpenGL pass consumes them. */
final class FpeStockGeometry {
    static final String PACKAGE = "com.fadedmods.evolution.rendering.perspective.";
    private static final int STRIDE = FpeVulkanPacket.VERTEX_FLOATS;
    private static final int TRIANGLE = STRIDE * 3;

    enum Missing {
        FULL_STOCK_MESH, WATER, GRASS, FOLIAGE, REFLECTIVE_GLASS, MATERIAL_SHADER, NATURAL_LIGHTING,
        WIND, SNOW, DOOR_MODELS, MOVING_PROPS, PLAYGROUND, FENCE_DATA, TEXTURE, INVALID_GEOMETRY, BUFFER_LIMIT
    }

    record View(int width, int height, float rightX, float rightZ, float[] camera) {}
    record Parts(List<FpeVulkanPacket.Batch> terrain, List<FpeVulkanPacket.Batch> translucent, EnumSet<Missing> missing) {}

    private final Method meshVertices;
    private final Method meshBatches;
    private final Method meshTranslucent;
    private final Method fenceBatches;
    private final Method fenceOffsets;
    private final Method portals;
    private final Method playground;
    private final Method movingProps;
    private final Method grass;
    private final Method batchPage;
    private final Method batchFirst;
    private final Method batchCount;
    private final Method batchOpacity;
    private final Method batchFoliage;
    private final Method batchGlazing;
    private final Method fenceMesh;
    private final Method fenceFirst;
    private final Method fenceCount;
    private final Method fenceVertices;
    private final Method fenceIndices;
    private final Method fenceAtlas;
    private final Method fallback;
    private final Method snowPage;
    private final Method mode;
    private final Method view;
    private final Method projection;
    private final Method eye;
    private final Method width;
    private final Method height;
    private final Method terrain;
    private final Method terrainExtended;
    private final Method terrainExtent;
    private final Field terrainX;
    private final Field terrainY;
    private final Field terrainSide;
    private final Field terrainElevations;
    private final Method daylight;
    private final Method horizon;
    private final Method fog;
    private final Method lowMist;
    private final Method naturalWeather;
    private final Method sceneVertices;
    private final Method sceneSpans;
    private final Method spanPage;
    private final Method spanFirst;
    private final Method spanCount;
    private Object previousMesh;
    private BitSet previousFallbacks;
    private Parts previousParts;
    private float previousRightX;
    private float previousRightZ;
    private boolean previousLegacyLighting;

    FpeStockGeometry(ClassLoader loader) throws ReflectiveOperationException {
        Class<?> mesh = support(loader, "PerspectiveScene$Mesh");
        Class<?> batch = support(loader, "PerspectiveScene$Batch");
        Class<?> fence = support(loader, "PerspectiveScene$FenceBatch");
        Class<?> fenceSurface = support(loader, "PerspectiveFenceMeshes$Mesh");
        Class<?> frame = support(loader, "PerspectiveCamera$Frame");
        Class<?> landscape = support(loader, "PerspectiveTerrain");
        Class<?> atmosphere = support(loader, "PerspectiveAtmosphere");
        Class<?> weather = support(loader, "PerspectiveAtmosphere$Weather");
        Class<?> scene = support(loader, "PerspectiveVulkanBackend$Scene");
        Class<?> span = support(loader, "PerspectiveVulkanBackend$Span");
        meshVertices = accessor(mesh, "vertices");
        meshBatches = accessor(mesh, "batches");
        meshTranslucent = accessor(mesh, "translucent");
        fenceBatches = accessor(mesh, "fenceBatches");
        fenceOffsets = accessor(mesh, "fenceOffsets");
        portals = accessor(mesh, "portals");
        playground = accessor(mesh, "playground");
        movingProps = accessor(mesh, "movingProps");
        grass = accessor(mesh, "grass");
        batchPage = accessor(batch, "page");
        batchFirst = accessor(batch, "first");
        batchCount = accessor(batch, "count");
        batchOpacity = accessor(batch, "opacity");
        batchFoliage = accessor(batch, "foliage");
        batchGlazing = accessor(batch, "glazing");
        fenceMesh = accessor(fence, "mesh");
        fenceFirst = accessor(fence, "first");
        fenceCount = accessor(fence, "count");
        fenceVertices = accessor(fenceSurface, "vertices");
        fenceIndices = accessor(fenceSurface, "indices");
        fenceAtlas = accessor(support(loader, "PerspectiveFenceMeshes"), "atlas");
        fallback = accessor(support(loader, "PerspectiveScene$PortalBatch"), "fallback");
        snowPage = accessor(support(loader, "PerspectiveWinterTrails"), "snowPage");
        mode = accessor(frame, "mode");
        view = accessor(frame, "view");
        projection = accessor(frame, "projection");
        eye = accessor(frame, "eye");
        width = accessor(frame, "width");
        height = accessor(frame, "height");
        terrain = accessor(frame, "terrain");
        terrainExtended = accessor(landscape, "extended");
        terrainExtent = accessor(landscape, "extent");
        terrainX = field(landscape, "minX");
        terrainY = field(landscape, "minZ");
        terrainSide = field(landscape, "width");
        terrainElevations = field(landscape, "elevations");
        daylight = accessor(weather, "daylight");
        horizon = accessor(weather, "horizon");
        fog = accessor(weather, "fog");
        lowMist = accessor(weather, "lowMist");
        naturalWeather = accessor(atmosphere, "naturalWeather");
        sceneVertices = accessor(scene, "vertices");
        sceneSpans = accessor(scene, "spans");
        spanPage = accessor(span, "page");
        spanFirst = accessor(span, "first");
        spanCount = accessor(span, "count");
    }

    static Class<?> support(ClassLoader loader, String name) throws ClassNotFoundException {
        return Class.forName(PACKAGE + name, false, loader);
    }

    static Method accessor(Class<?> owner, String name, Class<?>... signature) throws ReflectiveOperationException {
        Method method = owner.getDeclaredMethod(name, signature);
        if (!method.trySetAccessible()) throw new IllegalAccessException(method.toString());
        return method;
    }

    static Field field(Class<?> owner, String name) throws ReflectiveOperationException {
        Field field = owner.getDeclaredField(name);
        if (!field.trySetAccessible()) throw new IllegalAccessException(field.toString());
        return field;
    }

    FpeVulkanPacket.ActorTerrain actorTerrain(Object frame) throws ReflectiveOperationException {
        Object landscape = terrain.invoke(frame);
        if (landscape == null) return new FpeVulkanPacket.ActorTerrain(0, 0, 0, new float[0]);
        return new FpeVulkanPacket.ActorTerrain(terrainX.getInt(landscape), terrainY.getInt(landscape),
                terrainSide.getInt(landscape), (float[]) terrainElevations.get(landscape));
    }

    View viewFromDrawer(Object frame, Object weather) throws ReflectiveOperationException {
        if (frame == null || weather == null || !"ISOMETRIC_3D".equals(((Enum<?>) mode.invoke(frame)).name()))
            return null;
        Matrix4f transform = (Matrix4f) view.invoke(frame);
        Vector3f position = (Vector3f) eye.invoke(frame);
        Vector3f sky = (Vector3f) horizon.invoke(weather);
        float[] camera = new float[28];
        var localRotation = new Matrix4f(transform).setTranslation(0f, 0f, 0f);
        new Matrix4f((Matrix4f) projection.invoke(frame)).mul(localRotation).get(camera);
        camera[16] = position.x;
        camera[17] = position.y;
        camera[18] = position.z;
        camera[19] = (float) daylight.invoke(weather);
        camera[20] = sky.x;
        camera[21] = sky.y;
        camera[22] = sky.z;

        boolean natural = (boolean) naturalWeather.invoke(null);
        float low = natural ? 33f : 34f;
        float high = natural ? 44f : 53f;
        Object landscape = terrain.invoke(frame);
        if (landscape != null && (boolean) terrainExtended.invoke(landscape)) {
            low += 8f;
            high += 16f;
            if ("WIDE".equals(((Enum<?>) terrainExtent.invoke(landscape)).name())) {
                low += 6f;
                high += 14f;
            }
        }
        float veil = natural ? (float) lowMist.invoke(weather) : 0f;
        float mist = (float) fog.invoke(weather);
        camera[23] = low - (veil > 0f ? veil * 8f : mist * 11f);
        camera[24] = high - (veil > 0f ? veil * 11f : mist * 14f);
        if (!FpeVulkanPacket.orthographic(camera)) return null;
        return new View((int) width.invoke(frame), (int) height.invoke(frame), transform.m00(), transform.m20(), camera);
    }

    Matrix4f projectionForEffects(Object frame) throws ReflectiveOperationException {
        return new Matrix4f((Matrix4f) projection.invoke(frame)).mul((Matrix4f) view.invoke(frame));
    }

    View viewFromHost(Object frame, float[] camera) throws ReflectiveOperationException {
        if (frame == null || !FpeVulkanPacket.orthographic(camera) ||
                !"ISOMETRIC_3D".equals(((Enum<?>) mode.invoke(frame)).name())) return null;
        Matrix4f transform = (Matrix4f) view.invoke(frame);
        Vector3f position = (Vector3f) eye.invoke(frame);
        if (camera[16] != position.x || camera[17] != position.y || camera[18] != position.z) return null;
        var localRotation = new Matrix4f(transform).setTranslation(0f, 0f, 0f);
        float[] matrix = new Matrix4f((Matrix4f) projection.invoke(frame)).mul(localRotation).get(new float[16]);
        for (int i = 0; i < matrix.length; i++) {
            if (matrix[i] != camera[i]) return null;
        }
        return new View((int) width.invoke(frame), (int) height.invoke(frame), transform.m00(), transform.m20(), camera);
    }

    boolean legacyLighting() throws ReflectiveOperationException {
        return !(boolean) naturalWeather.invoke(null);
    }

    Parts opaqueSubsets(Object scene, float[] camera) throws ReflectiveOperationException {
        var result = new Collector();
        result.missing.add(Missing.FULL_STOCK_MESH);
        float[] rows = (float[]) sceneVertices.invoke(scene);
        float length = (float) Math.sqrt(camera[0] * camera[0] + camera[4] * camera[4] + camera[8] * camera[8]);
        if (!(length > 0f) || !Float.isFinite(length)) return result.parts();
        for (Object span : (List<?>) sceneSpans.invoke(scene)) {
            result.surface((Texture) spanPage.invoke(span), rows, (int) spanFirst.invoke(span),
                    (int) spanCount.invoke(span), 1f, false, camera[0] / length, camera[8] / length);
        }
        return result.parts();
    }

    synchronized Parts worldMesh(Object mesh, View view, BitSet portalFallbacks, boolean legacyLighting)
            throws ReflectiveOperationException {
        if (previousMesh == mesh && previousParts != null && previousRightX == view.rightX &&
                previousRightZ == view.rightZ && previousLegacyLighting == legacyLighting &&
                Objects.equals(previousFallbacks, portalFallbacks)) {
            return previousParts;
        }
        var result = new Collector();
        if (!legacyLighting) result.missing.add(Missing.NATURAL_LIGHTING);
        float[] rows = (float[]) meshVertices.invoke(mesh);
        Object snow = snowPage.invoke(null);
        for (Object batch : (List<?>) meshBatches.invoke(mesh))
            surface(result, rows, batch, snow, view, false);
        for (Object batch : (List<?>) meshTranslucent.invoke(mesh))
            surface(result, rows, batch, snow, view, true);
        fences(result, mesh);

        List<?> doors = (List<?>) portals.invoke(mesh);
        for (int i = 0; i < doors.size(); i++) {
            if (portalFallbacks == null || !portalFallbacks.get(i)) {
                result.missing.add(Missing.DOOR_MODELS);
                continue;
            }
            Object batch = fallback.invoke(doors.get(i));
            if (batch != null) surface(result, rows, batch, snow, view, false);
        }
        if (!((List<?>) playground.invoke(mesh)).isEmpty()) result.missing.add(Missing.PLAYGROUND);
        if (!((List<?>) movingProps.invoke(mesh)).isEmpty()) result.missing.add(Missing.MOVING_PROPS);
        if (((float[]) grass.invoke(mesh)).length > 0) result.missing.add(Missing.GRASS);
        Parts parts = result.parts();
        if (!parts.missing().contains(Missing.TEXTURE) && !parts.missing().contains(Missing.FENCE_DATA)) {
            previousMesh = mesh;
            previousRightX = view.rightX;
            previousRightZ = view.rightZ;
            previousLegacyLighting = legacyLighting;
            previousFallbacks = portalFallbacks == null ? null : (BitSet) portalFallbacks.clone();
            previousParts = parts;
        }
        return parts;
    }

    synchronized void retire() {
        previousMesh = null;
        previousFallbacks = null;
        previousParts = null;
    }

    private void surface(Collector out, float[] rows, Object batch, Object snow, View view, boolean blend)
            throws ReflectiveOperationException {
        Texture texture = (Texture) batchPage.invoke(batch);
        if (texture == null) out.missing.add(Missing.WATER);
        else if (texture == snow) out.missing.add(Missing.SNOW);
        else if ((boolean) batchFoliage.invoke(batch)) out.missing.add(Missing.FOLIAGE);
        else if ((boolean) batchGlazing.invoke(batch)) out.missing.add(Missing.REFLECTIVE_GLASS);
        else out.surface(texture, rows, (int) batchFirst.invoke(batch), (int) batchCount.invoke(batch),
                    (float) batchOpacity.invoke(batch), blend, view.rightX, view.rightZ);
    }

    private void fences(Collector out, Object mesh) throws ReflectiveOperationException {
        var batches = (List<?>) fenceBatches.invoke(mesh);
        if (batches.isEmpty()) return;
        Texture atlas = (Texture) fenceAtlas.invoke(null);
        float[] offsets = (float[]) fenceOffsets.invoke(mesh);
        if (!ready(atlas)) {
            out.missing.add(Missing.FENCE_DATA);
            return;
        }
        for (Object batch : batches) {
            Object model = fenceMesh.invoke(batch);
            float[] corners = (float[]) fenceVertices.invoke(model);
            short[] indices = (short[]) fenceIndices.invoke(model);
            int first = (int) fenceFirst.invoke(batch), count = (int) fenceCount.invoke(batch);
            long size = (long) indices.length * count;
            boolean valid = first >= 0 && count >= 0 && (long) first + count <= offsets.length / 3 &&
                    indices.length % 3 == 0 && corners.length % 5 == 0;
            for (short index : indices)
                if (Short.toUnsignedInt(index) >= corners.length / 5) { valid = false; break; }
            if (!valid || size > out.remaining()) {
                out.missing.add(valid ? Missing.BUFFER_LIMIT : Missing.FENCE_DATA);
                continue;
            }
            float[] packed = new float[(int) size * STRIDE];
            int dst = 0;
            for (int instance = first; instance < first + count; instance++) {
                int offset = instance * 3;
                for (short index : indices) {
                    int vertex = Short.toUnsignedInt(index) * 5;
                    packed[dst++] = corners[vertex] + offsets[offset];
                    packed[dst++] = corners[vertex + 1] + offsets[offset + 1];
                    packed[dst++] = corners[vertex + 2] + offsets[offset + 2];
                    packed[dst++] = corners[vertex + 3];
                    packed[dst++] = corners[vertex + 4];
                    packed[dst++] = 0.89f;
                    packed[dst++] = 1f;
                }
            }
            out.add(atlas, packed, false);
        }
    }

    private static boolean ready(Texture texture) {
        return texture != null && texture.isReady() && !texture.isDestroyed() && texture.getTextureId() != null;
    }

    private static final class Collector {
        private final List<FpeVulkanPacket.Batch> terrain = new ArrayList<>();
        private final List<FpeVulkanPacket.Batch> translucent = new ArrayList<>();
        private final EnumSet<Missing> missing = EnumSet.noneOf(Missing.class);
        private int vertices;

        Parts parts() { return new Parts(List.copyOf(terrain), List.copyOf(translucent), missing.clone()); }
        int remaining() { return FpeVulkanPacket.MAX_VERTICES - vertices; }

        void surface(Texture texture, float[] source, int first, int count, float alpha, boolean blend,
                     float rightX, float rightZ) {
            if (!ready(texture)) {
                missing.add(Missing.TEXTURE);
                return;
            }
            if (first < 0 || count <= 0 || first % 3 != 0 || count % 3 != 0 ||
                    (long) first + count > source.length / STRIDE || !Float.isFinite(alpha) || alpha < 0f || alpha > 1f) {
                missing.add(Missing.INVALID_GEOMETRY);
                return;
            }
            if (count > remaining()) {
                missing.add(Missing.BUFFER_LIMIT);
                return;
            }
            float[] packed = new float[count * STRIDE];
            int dst = 0;
            int stop = (first + count) * STRIDE;
            for (int at = first * STRIDE; at < stop; at += TRIANGLE) {
                if (!ordinary(source, at)) continue;
                for (int row = at; row < at + TRIANGLE; row += STRIDE) {
                    float side = source[row + 6];
                    packed[dst++] = source[row] + rightX * side;
                    packed[dst++] = source[row + 1];
                    packed[dst++] = source[row + 2] + rightZ * side;
                    System.arraycopy(source, row + 3, packed, dst, 3);
                    dst += 3;
                    packed[dst++] = alpha;
                }
            }
            if (dst != packed.length) packed = Arrays.copyOf(packed, dst);
            add(texture, packed, blend);
        }

        private boolean ordinary(float[] data, int start) {
            for (int row = start; row < start + TRIANGLE; row += STRIDE) {
                for (int field = 0; field < STRIDE; field++) {
                    if (!Float.isFinite(data[row + field])) {
                        missing.add(Missing.INVALID_GEOMETRY);
                        return false;
                    }
                }
                float shade = data[row + 5], selector = data[row + 6];
                if (shade < 0f) {
                    missing.add(Missing.SNOW);
                    return false;
                }
                if (selector <= -32f || selector >= -31f && selector <= -30f ||
                        selector >= -29f && selector <= -28f || selector >= -25.2f && selector <= -24f) {
                    missing.add(Missing.WIND);
                    return false;
                }
                if (selector == 14f || selector == 14.5f || selector > 15.5f) {
                    missing.add(Missing.MATERIAL_SHADER);
                    return false;
                }
            }
            return true;
        }

        void add(Texture texture, float[] rows, boolean blend) {
            if (rows.length == 0) return;
            var mode = blend ? FpeVulkanPacket.Mode.BLEND : FpeVulkanPacket.Mode.CUTOUT;
            var batch = FpeVulkanPacket.Batch.take(texture, mode, rows);
            (blend ? translucent : terrain).add(batch);
            vertices += batch.vertexCount();
        }
    }
}
