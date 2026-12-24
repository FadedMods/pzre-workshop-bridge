package pzre.bridge;

import com.fadedmods.fjl.core.compat.zombiebuddy.ZombieBuddyDiscovery;
import com.fadedmods.fjl.core.compat.zombiebuddy.ZombieBuddyRuntime;
import com.fadedmods.fjl.core.log.FJLLoggerImpl;
import java.nio.file.Files;
import java.nio.file.Path;
import java.util.List;

/**
 * Offline Java admission and entry-point diagnostic for the installed client.
 * Run twice in separate JVMs. Stock classes are a control, never a substitute
 * for the PZRE classpath. No game, Lua state or native hooks are started here.
 */
public final class EFZStartupCheck {
    private static final String ID = "EscapeFromZomboidFirearms";
    private static final String PACKAGE = "pz.escapefromzomboidfirearms.zb";
    private static final String CLIENT = "7a5e15ce33bd7945aeb39f3eebcacfe45e97558e73b4aab63bf7d4c07d246bc2";
    public static void main(String[] args) throws Exception {
        Path home = Path.of(".").toRealPath();
        var plugin = ZombieBuddyDiscovery.discover(Path.of(args[0]), ID, "42.23.0");
        if (plugin == null || !ID.equals(plugin.getZombieBuddyMetadata().modId()) ||
                !PACKAGE.equals(plugin.getZombieBuddyMetadata().packageName()) ||
                !CLIENT.equals(plugin.getSha256())) throw new IllegalArgumentException("Expected EFZ 1.2.5.2");
        var origin = ClassLoader.getSystemResource("zombie/characters/IsoPlayer.class");
        if (origin == null || !(origin.openConnection() instanceof java.net.JarURLConnection jar) ||
                !Files.isSameFile(Path.of(jar.getJarFileURL().toURI()), Path.of(args[1])))
            throw new IllegalStateException("Unexpected game classes " + origin);
        System.out.println("EFZ Java control on " + Path.of(args[1]).getFileName() + " " + CLIENT);
        var logger = new FJLLoggerImpl("EFZ-Java-Control", home.resolve("startup.log"), false);
        var runtime = new ZombieBuddyRuntime(InstrumentationAgent.get(), logger, home);
        if (!runtime.isProvider()) throw new IllegalStateException(runtime.getYieldReason());
        var selected = List.of(plugin);
        runtime.installHooks(selected);
        var refused = runtime.prepareSelected(selected);
        if (!refused.isEmpty()) throw new IllegalStateException("EFZ refused " + refused);
        var failures = runtime.startPreloads();
        if (!failures.isEmpty()) throw new IllegalStateException("EFZ preloads " + failures);
        runtime.startMods(List.of(ID));
        var status = ZombieBuddyRuntime.getModStatuses().get(ID);
        if (status == null || !status.loaded()) throw new IllegalStateException("EFZ startup " + status);
        Object version = Class.forName(PACKAGE + ".TWZB").getMethod("version").invoke(null);
        if (!"1.2.5.2".equals(version)) throw new IllegalStateException("Unexpected version " + version);
        System.out.println("EFZ Java entry point loaded version=" + version + " (offline, no Lua exports tested)");
    }
}
