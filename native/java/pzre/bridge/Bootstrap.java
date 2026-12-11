package pzre.bridge;

import java.net.URL;
import java.net.URLClassLoader;
import java.nio.file.Path;
import java.util.jar.JarFile;
import java.util.jar.Manifest;

public final class Bootstrap {
    private Bootstrap() {}

    public static void run(String archive) throws Exception {
        Path path = Path.of(archive);
        String entrypoint;
        try (JarFile jar = new JarFile(path.toFile())) {
            Manifest manifest = jar.getManifest();
            entrypoint = manifest == null ? null : manifest.getMainAttributes().getValue("Pzre-Entrypoint");
        }
        if (entrypoint == null || entrypoint.isBlank()) {
            throw new IllegalArgumentException("Missing Pzre-Entrypoint manifest attribute");
        }
        try (URLClassLoader loader = new URLClassLoader(new URL[] {path.toUri().toURL()}, Mod.class.getClassLoader())) {
            Class<? extends Mod> type = Class.forName(entrypoint, true, loader).asSubclass(Mod.class);
            type.getDeclaredConstructor().newInstance().onGameBoot();
        }
    }
}
