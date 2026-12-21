package com.fadedmods.fjl.core.compat.zombiebuddy;

import com.fadedmods.fjl.api.FJLVersion;
import com.fadedmods.fjl.api.PluginEnvironment;
import com.fadedmods.fjl.api.PluginManifest;
import com.fadedmods.fjl.core.discovery.DiscoveredPlugin;
import com.fadedmods.fjl.core.util.HashUtil;
import java.net.URL;
import java.net.URLClassLoader;
import java.nio.file.Path;
import java.util.ArrayList;
import java.util.LinkedHashMap;
import java.util.List;
import java.util.Map;
import net.bytebuddy.dynamic.ClassFileLocator;

/** Compiles Workshop advice against stock classes without running mod entry points. */
public final class StockPatchCheck {
    public static void main(String[] args) throws Exception {
        Path stock = Path.of(args[0]);
        Path mod = Path.of(args[1]);
        Path manifestFile = Path.of(args[2]);
        String modId = args[3];
        String javaPackage = args[4];
        String zbMin = args[5];
        var manifest = new PluginManifest(1, "probe." + javaPackage, modId, FJLVersion.parse("0.0.0"),
                "Read-only patch compilation probe", List.of(), PluginEnvironment.CLIENT,
                FJLVersion.parse("0.4.0"), List.of("42.*"), Map.of(), Map.of(), Map.of(), Map.of(),
                List.of(), true, false);
        var metadata = new ZombieBuddyMetadata(modId, javaPackage, manifestFile, zbMin, null, false);
        var source = new DiscoveredPlugin(mod, manifest, HashUtil.sha256(mod), "stock-patch-probe", false, metadata);
        try (var resources = new URLClassLoader(new URL[] {stock.toUri().toURL()},
                StockPatchCheck.class.getClassLoader())) {
            var payload = ZombieBuddyJar.read(source, resources);
            var groups = new LinkedHashMap<String, List<ZombieBuddyJar.PatchSpec>>();
            for (var patch : payload.patches)
                groups.computeIfAbsent(patch.targetClass(), unused -> new ArrayList<>()).add(patch);
            int passedClasses = 0;
            int passedPatches = 0;
            int gameGroups = 0, gamePatches = 0, passedGameGroups = 0, passedGamePatches = 0;
            try (var loc = new ClassFileLocator.Compound(new ClassFileLocator.Simple(payload.classes),
                    ClassFileLocator.ForClassLoader.of(resources))) {
                for (var group : groups.entrySet()) {
                    String target = group.getKey();
                    var patches = group.getValue();
                    boolean game = target.startsWith("zombie.");
                    if (game) {
                        gameGroups++;
                        gamePatches += patches.size();
                    }
                    try {
                        var bytes = loc.locate(target);
                        if (!bytes.isResolved()) throw new IllegalStateException("Class absent");
                        ZombieBuddyRuntime.compilePatches(target, bytes.resolve(), patches, loc, null);
                        passedClasses++;
                        passedPatches += patches.size();
                        if (game) {
                            passedGameGroups++;
                            passedGamePatches += patches.size();
                        }
                    } catch (Exception | LinkageError error) {
                        System.out.printf("REJECT\t%s\t%d\t%s%n", target, patches.size(), error);
                    }
                }
            }
            System.out.printf("%s\t%d/%d game class groups compiled\t%d/%d game declarations in passing groups%n",
                    modId, passedGameGroups, gameGroups, passedGamePatches, gamePatches);
            System.out.printf("%s\t%d/%d patch groups compiled\t%d/%d declarations in passing groups%n",
                    modId, passedClasses, groups.size(), passedPatches, payload.patches.size());
            if (groups.isEmpty() || passedClasses != groups.size())
                throw new IllegalStateException("The stock patch compilation did not pass");
        }
    }
}
