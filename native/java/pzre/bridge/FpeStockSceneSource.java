package pzre.bridge;

import java.lang.reflect.Field;
import java.lang.reflect.Method;
import zombie.characters.IsoGameCharacter;
import zombie.iso.IsoCell;
import zombie.iso.areas.IsoBuilding;

/** Calls FPE's original CPU scenery collector without starting its OpenGL render pass. */
final class FpeStockSceneSource {
    record Scene(Object mesh, Object camera, Object weather, Object collector) {}

    private final Field scene;
    private final Field geometry;
    private final Method mode;
    private final Method battle;
    private final Method sharedPreview;
    private final Method extentForView;
    private final Method sceneryCeiling;
    private final Method vaultClearance;
    private final Method captureCamera;
    private final Method captureMesh;
    private final Method captureWeather;
    private final Method grassReady;
    private final Object local;
    private final Object outdoor;
    private final Object wide;

    FpeStockSceneSource(ClassLoader loader) throws ReflectiveOperationException {
        Class<?> world = FpeStockGeometry.support(loader, "PerspectiveWorld");
        Class<?> camera = FpeStockGeometry.support(loader, "PerspectiveCamera");
        Class<?> scenery = FpeStockGeometry.support(loader, "PerspectiveScene");
        Class<?> terrain = FpeStockGeometry.support(loader, "PerspectiveTerrain");
        Class<?> extent = FpeStockGeometry.support(loader, "PerspectiveTerrain$Extent");
        Class<?> frame = FpeStockGeometry.support(loader, "PerspectiveCamera$Frame");
        scene = FpeStockGeometry.field(world, "scene");
        geometry = FpeStockGeometry.field(world, "geometry");
        mode = FpeStockGeometry.accessor(camera, "mode");
        battle = FpeStockGeometry.accessor(FpeStockGeometry.support(loader, "PerspectiveMode"), "battle");
        sharedPreview = FpeStockGeometry.accessor(FpeStockGeometry.support(loader, "FieldSecurity"), "sharedPreview");
        extentForView = FpeStockGeometry.accessor(scenery, "terrainForView", IsoCell.class, float.class, float.class, extent);
        sceneryCeiling = FpeStockGeometry.accessor(scenery, "sceneryCeiling", int.class);
        vaultClearance = FpeStockGeometry.accessor(FpeStockGeometry.support(loader, "PerspectiveVault"), "clearance",
                IsoGameCharacter.class);
        captureCamera = FpeStockGeometry.accessor(camera, "capture", IsoCell.class, terrain, int.class, float.class);
        captureMesh = FpeStockGeometry.accessor(scenery, "capture", IsoCell.class, float.class, float.class,
                frame, IsoBuilding.class, boolean.class);
        captureWeather = FpeStockGeometry.accessor(FpeStockGeometry.support(loader, "PerspectiveAtmosphere"), "capture");
        grassReady = FpeStockGeometry.accessor(FpeStockGeometry.support(loader, "PerspectiveGeometry"), "grassReady");
        local = extent(extent, "LOCAL");
        outdoor = extent(extent, "OUTDOOR");
        wide = extent(extent, "WIDE");
    }

    Scene capture(IsoCell cell) throws ReflectiveOperationException {
        if (cell == null || !Boolean.getBoolean("fpe.perspective.enabled")) return null;
        Object currentMode = mode.invoke(null);
        if (!"ISOMETRIC_3D".equals(((Enum<?>) currentMode).name()) || (boolean) sharedPreview.invoke(null)) return null;
        var player = NativeActors.playerInstance();
        if (player == null || player.getCell() != cell) return null;
        var square = player.getCurrentSquare();
        float x = player.getX(), y = player.getY();
        boolean outside = square != null && square.isOutside();
        Object extent = outside && Boolean.getBoolean("fpe.perspective.wideOutdoorScenery") ? wide
                : outside && (boolean) battle.invoke(currentMode) ? outdoor : local;
        Object collector = scene.get(null);
        Object terrain = extentForView.invoke(collector, cell, x, y, extent);
        if (terrain == null) return null;
        Object camera = captureCamera.invoke(null, cell, terrain,
                sceneryCeiling.invoke(collector, (int) Math.floor(player.getZ())), vaultClearance.invoke(null, player));
        if (camera == null) return null;
        Object mesh = captureMesh.invoke(collector, cell, x, y, camera,
                square == null ? null : square.getBuilding(), grassReady.invoke(geometry.get(null)));
        if (mesh == null) return null;
        return new Scene(mesh, camera, captureWeather.invoke(null), collector);
    }

    private static Object extent(Class<?> extent, String name) throws NoSuchFieldException {
        for (Object value : extent.getEnumConstants()) {
            if (name.equals(((Enum<?>) value).name())) return value;
        }
        throw new NoSuchFieldException(extent.getName() + "." + name);
    }

}
