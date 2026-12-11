package pzre.bridge;

import java.io.IOException;
import java.lang.invoke.MethodHandle;
import java.lang.invoke.MethodHandles;
import java.lang.invoke.MethodType;
import java.net.URL;
import java.net.URLClassLoader;
import java.nio.file.Path;
import java.util.List;
import zombie.ui.UI3DModel;

public final class CharacterRotation {
    private record Binding(URLClassLoader loader, MethodHandle setAngle, UI3DModel view) {}

    private static Binding binding;

    private CharacterRotation() {}

    static void bind(Path original) throws IOException, ReflectiveOperationException {
        var loader = new URLClassLoader(new URL[] {original.toUri().toURL()}, CharacterRotation.class.getClassLoader());
        try {
            Class<?> api = Class.forName("kjcs.Api", false, loader);
            if (!"ok".equals(api.getMethod("problem").invoke(null)))
                throw new IOException("The original KJ preview API rejected its model");
            var method = MethodHandles.publicLookup().findStatic(api, "setAngle",
                    MethodType.methodType(boolean.class, Object.class, double.class));

            Class<?> exposer = Class.forName("me.zed_0xff.zombie_buddy.Exposer");
            Class<?> main = Class.forName("kjcs.Main", true, loader);
            main.getMethod("main", String[].class).invoke(null, (Object) new String[0]);
            Object exposed = exposer.getMethod("getExposedClasses").invoke(null);
            if (!(exposed instanceof List<?> types) || !types.contains(api))
                throw new IOException("KJ Character Studio did not register its Java API");

            binding = new Binding(loader, method, new UI3DModel());
        } catch (IOException | ReflectiveOperationException | LinkageError | RuntimeException failure) {
            try {
                loader.close();
            } catch (IOException closeFailure) {
                failure.addSuppressed(closeFailure);
            }
            throw failure;
        }
    }

    public static boolean ready() {
        return binding != null;
    }

    public static double turn(double radians) throws Throwable {
        Binding active = binding;
        if (active == null || !(boolean) active.setAngle().invokeExact((Object) active.view(), radians))
            throw new IllegalStateException("The original KJ Java method could not rotate the preview");
        return active.view().previewYaw();
    }
}
