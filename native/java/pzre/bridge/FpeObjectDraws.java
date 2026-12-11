package pzre.bridge;

import java.lang.reflect.Field;
import java.lang.reflect.Method;
import java.util.ArrayList;
import java.util.List;
import pzre.bridge.FpeVulkanPacket.Batch;
import pzre.bridge.FpeVulkanPacket.Mode;
import zombie.core.textures.Texture;

/** Translates the original FPE object-art drawer's authored mesh and paint before its OpenGL pass. */
final class FpeObjectDraws {
    private static final float HEIGHT_SCALE = 1.1635077f;
    private static final int MESH_FIELDS = 6;
    private static final int PACKED_FIELDS = FpeVulkanPacket.COLORED_VERTEX_FLOATS;

    private final Class<?> drawType;
    private final Class<?> groupType;
    private final Field group;
    private final Field frame;
    private final Field model;
    private final Field images;
    private final Field section;
    private final Field garage;
    private final Field solid;
    private final Field mirrorX;
    private final Field mirrorZ;
    private final Field fitAxis;
    private final Field sill;
    private final Field daylight;
    private final Field[] location;
    private final Field[] tint;
    private final Method owner;
    private final Method opacity;
    private final Method assetMesh;
    private final Method placement;
    private final Method parts;
    private final Method partVertices;
    private final Method partIndices;
    private final Method partMaterial;
    private final Method[] anchor;
    private final Method rotationCos;
    private final Method rotationSin;
    private final Method scale;
    private final Method near;
    private final Method far;

    FpeObjectDraws(ClassLoader loader) throws ReflectiveOperationException {
        drawType = FpeStockGeometry.support(loader, "PerspectiveObjectArt$Draw");
        groupType = FpeStockGeometry.support(loader, "PerspectiveObjectArt$DrawGroup");
        group = FpeStockGeometry.field(groupType, "draws");
        frame = field("frame");
        model = field("model");
        images = field("images");
        section = field("section");
        garage = field("garage");
        solid = field("solid");
        mirrorX = field("mirrorX");
        mirrorZ = field("mirrorZ");
        fitAxis = field("fitAxis");
        sill = field("sill");
        daylight = field("daylight");
        location = new Field[]{field("x"), field("y"), field("z")};
        tint = new Field[]{field("red"), field("green"), field("blue"), field("alpha")};

        Class<?> asset = model.getType();
        owner = FpeStockGeometry.accessor(asset, "owner");
        opacity = FpeStockGeometry.accessor(owner.getReturnType(), "opacity", int.class);
        assetMesh = FpeStockGeometry.accessor(asset, "mesh");
        placement = FpeStockGeometry.accessor(asset, "placement");
        Class<?> binding = placement.getReturnType();
        anchor = new Method[]{FpeStockGeometry.accessor(binding, "x"), FpeStockGeometry.accessor(binding, "height"),
                FpeStockGeometry.accessor(binding, "z")};
        rotationCos = FpeStockGeometry.accessor(binding, "cosine");
        rotationSin = FpeStockGeometry.accessor(binding, "sine");
        scale = FpeStockGeometry.accessor(binding, "scale");
        near = FpeStockGeometry.accessor(sill.getType(), "near");
        far = FpeStockGeometry.accessor(sill.getType(), "far");

        parts = FpeStockGeometry.accessor(assetMesh.getReturnType(), "parts");
        Class<?> part = parts.getReturnType().getComponentType();
        partVertices = FpeStockGeometry.accessor(part, "vertices");
        partIndices = FpeStockGeometry.accessor(part, "indices");
        partMaterial = FpeStockGeometry.accessor(part, "material");
    }

    private Field field(String name) throws ReflectiveOperationException { return FpeStockGeometry.field(drawType, name); }

    static boolean owns(Object drawer, ClassLoader loader) {
        Class<?> type = drawer.getClass();
        if (type.getClassLoader() != loader) return false;
        String prefix = FpeStockGeometry.PACKAGE + "PerspectiveObjectArt$";
        return type.getName().equals(prefix + "Draw") || type.getName().equals(prefix + "DrawGroup");
    }

    List<Batch> read(Object drawer, Object camera) throws ReflectiveOperationException {
        var batches = new ArrayList<Batch>();
        int remaining = FpeVulkanPacket.MAX_VERTICES;
        var draws = drawer.getClass() == groupType ? (List<?>) group.get(drawer) : List.of(drawer);
        for (Object draw : draws) {
            if (draw == null || draw.getClass() != drawType || frame.get(draw) != camera ||
                    section.get(draw) != null || garage.get(draw) != null) return List.of();
            remaining = append(draw, batches, remaining);
            if (remaining < 0) return List.of();
        }
        return batches;
    }

    private int append(Object draw, List<Batch> batches, int remaining) throws ReflectiveOperationException {
        Object asset = model.get(draw);
        Object binding = placement.invoke(asset);
        Object art = owner.invoke(asset);
        var surfaces = (Object[]) parts.invoke(assetMesh.invoke(asset));
        var textures = (Texture[]) images.get(draw);
        if (surfaces.length != textures.length) return -1;

        boolean cutout = solid.getBoolean(draw);
        boolean flipX = mirrorX.getBoolean(draw), flipZ = mirrorZ.getBoolean(draw);
        int fitted = fitAxis.getInt(draw);
        float originX = location[0].getFloat(draw) + (float) anchor[0].invoke(binding);
        float originY = location[1].getFloat(draw) + (float) anchor[1].invoke(binding) * HEIGHT_SCALE;
        float originZ = location[2].getFloat(draw) + (float) anchor[2].invoke(binding);
        float cosine = (float) rotationCos.invoke(binding), sine = (float) rotationSin.invoke(binding);
        float heightScale = (float) scale.invoke(binding) * HEIGHT_SCALE;
        Object threshold = sill.get(draw);
        if (fitted < 0 || fitted > 2 || threshold == null || heightScale <= 0f) return -1;
        float low = (float) near.invoke(threshold), high = (float) far.invoke(threshold);
        float light = 0.57f + 0.43f * daylight.getFloat(draw);
        float red = tint[0].getFloat(draw) * light, green = tint[1].getFloat(draw) * light,
                blue = tint[2].getFloat(draw) * light, alpha = tint[3].getFloat(draw);

        for (int surface = 0; surface < surfaces.length; surface++) {
            Object part = surfaces[surface];
            var vertices = (float[]) partVertices.invoke(part);
            var indices = (short[]) partIndices.invoke(part);
            Texture texture = textures[surface];
            if (indices.length == 0) continue;
            if (texture == null || texture.getTextureId() == null || indices.length > remaining ||
                    indices.length % 3 != 0 || vertices.length % MESH_FIELDS != 0) return -1;
            float opacityValue = cutout ? 1f : alpha * (float) opacity.invoke(art, partMaterial.invoke(part));

            float[] rows = new float[indices.length * PACKED_FIELDS];
            int output = 0;
            for (short index : indices) {
                int at = Short.toUnsignedInt(index) * MESH_FIELDS;
                if (at >= vertices.length) return -1;
                float x = flipX ? -1f - vertices[at] : vertices[at];
                float z = flipZ ? -1f - vertices[at + 2] : vertices[at + 2];
                float height = vertices[at + 1];
                if (fitted != 0) {
                    if (fitted == 1) x = clamp(x, -0.5f, 0.5f);
                    else z = clamp(z, -0.5f, 0.5f);
                    float along = (fitted == 1 ? x : z) + 0.5f;
                    float rise = low + (high - low) * along;
                    height += rise * clamp(1f - height / 2.44f, 0f, 1f) / heightScale;
                }
                float shade = cutout ? vertices[at + 5] : 1f;
                rows[output++] = originX + cosine * x - sine * z;
                rows[output++] = originY + heightScale * height;
                rows[output++] = originZ + sine * x + cosine * z;
                rows[output++] = vertices[at + 3];
                rows[output++] = vertices[at + 4];
                rows[output++] = red * shade;
                rows[output++] = green * shade;
                rows[output++] = blue * shade;
                rows[output++] = opacityValue;
            }
            remaining -= indices.length;
            batches.add(Batch.effect(texture, cutout ? Mode.PROP_CUTOUT : Mode.EFFECT_BLEND, rows));
        }
        return remaining;
    }

    private static float clamp(float value, float min, float max) { return Math.max(min, Math.min(max, value)); }
}
