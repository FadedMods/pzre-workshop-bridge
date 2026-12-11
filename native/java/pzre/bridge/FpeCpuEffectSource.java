package pzre.bridge;

import java.lang.reflect.Method;
import java.lang.reflect.Proxy;
import java.util.function.Consumer;
import org.joml.Matrix4f;
import org.joml.Vector3f;
import zombie.characters.IsoPlayer;
import zombie.iso.IsoCell;

/** Invokes FPE's original CPU effect producers for the bridge-owned ISO3D pass. */
final class FpeCpuEffectSource {
    private final Method eye;
    private final Method view;
    private final Method projection;
    private final Method daylight;
    private final Method ground;
    private final Method impact;
    private final Method firearm;
    private final Method fixtures;
    private final Method trails;
    private final Class<?> groundType;

    FpeCpuEffectSource(ClassLoader loader) throws ReflectiveOperationException {
        Class<?> camera = FpeStockGeometry.support(loader, "PerspectiveCamera$Frame");
        Class<?> weather = FpeStockGeometry.support(loader, "PerspectiveAtmosphere$Weather");
        Class<?> scenery = FpeStockGeometry.support(loader, "PerspectiveScene");
        eye = FpeStockGeometry.accessor(camera, "eye");
        view = FpeStockGeometry.accessor(camera, "view");
        projection = FpeStockGeometry.accessor(camera, "projection");
        ground = FpeStockGeometry.accessor(camera, "ground", float.class, float.class, float.class);
        daylight = FpeStockGeometry.accessor(weather, "daylight");
        Class<?> effects = Class.forName("com.fadedmods.evolution.effects.ImpactEffects", false, loader);
        groundType = Class.forName(effects.getName() + "$Ground", false, loader);
        impact = FpeStockGeometry.accessor(effects, "submitPerspective", IsoCell.class, Vector3f.class,
                Matrix4f.class, Matrix4f.class, groundType, int.class);
        firearm = FpeStockGeometry.accessor(FpeStockGeometry.support(loader, "PerspectiveFirearmVisuals"),
                "submit", camera, float.class);
        fixtures = FpeStockGeometry.accessor(FpeStockGeometry.support(loader, "PerspectiveFixtureWater"),
                "submit", IsoPlayer.class, camera, float.class);
        trails = FpeStockGeometry.accessor(FpeStockGeometry.support(loader, "PerspectiveWinterTrails"),
                "submit", IsoCell.class, IsoPlayer.class, camera, scenery);
    }

    void submit(IsoCell cell, FpeStockSceneSource.Scene scene, Consumer<Throwable> onFailure)
            throws ReflectiveOperationException {
        IsoPlayer player = IsoPlayer.getInstance();
        if (player == null || scene.weather() == null) return;
        Object camera = scene.camera();
        float light = (float) daylight.invoke(scene.weather());
        invoke(trails, onFailure, cell, player, camera, scene.collector());
        invoke(fixtures, onFailure, player, camera, light);
        invoke(firearm, onFailure, camera, light);
        Object surface = Proxy.newProxyInstance(groundType.getClassLoader(), new Class<?>[]{groundType},
                (proxy, method, args) -> ground.invoke(camera, args));
        invoke(impact, onFailure, cell, eye.invoke(camera), view.invoke(camera), projection.invoke(camera),
                surface, player.getPlayerNum());
    }

    private static void invoke(Method method, Consumer<Throwable> onFailure, Object... args) {
        try {
            method.invoke(null, args);
        } catch (ReflectiveOperationException | RuntimeException | LinkageError failure) {
            onFailure.accept(failure.getCause() != null ? failure.getCause() : failure);
        }
    }
}
