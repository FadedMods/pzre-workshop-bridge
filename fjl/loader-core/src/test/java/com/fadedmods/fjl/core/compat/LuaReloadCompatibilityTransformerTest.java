package com.fadedmods.fjl.core.compat;

import com.fadedmods.fjl.core.log.FJLLoggerImpl;
import org.junit.jupiter.api.Test;
import org.objectweb.asm.ClassReader;
import org.objectweb.asm.tree.ClassNode;
import org.objectweb.asm.tree.MethodInsnNode;

import java.nio.file.Files;
import java.nio.file.Path;
import java.util.List;
import java.util.zip.ZipFile;

import static org.junit.jupiter.api.Assertions.*;
import static org.junit.jupiter.api.Assumptions.assumeTrue;

class LuaReloadCompatibilityTransformerTest {
    @Test
    void matchesOnlyIdentifiedSourceFiles() {
        assertFalse(LuaReloadCompatibilityTransformer.sameSourceFile(null, null));
        assertFalse(LuaReloadCompatibilityTransformer.sameSourceFile(null, "callbacks.lua"));
        assertFalse(LuaReloadCompatibilityTransformer.sameSourceFile("callbacks.lua", null));
        assertFalse(LuaReloadCompatibilityTransformer.sameSourceFile("callbacks.lua", "other.lua"));
        assertTrue(LuaReloadCompatibilityTransformer.sameSourceFile("callbacks.lua", "callbacks.lua"));
    }

    @Test
    void patchesOnlyFilenameComparisonInInstalledGame() throws Exception {
        String gameRoot = System.getenv("PZ_GAME_DIR");
        assumeTrue(gameRoot != null && !gameRoot.isBlank(), "PZ_GAME_DIR required");
        Path jar = Path.of(gameRoot).resolve("projectzomboid.jar");
        assumeTrue(Files.isRegularFile(jar), "projectzomboid.jar required");
        var transformer = new LuaReloadCompatibilityTransformer(FJLLoggerImpl.bootstrap(false));
        try (ZipFile zip = new ZipFile(jar.toFile())) {
            for (String name : List.of("zombie/Lua/LuaEventManager", "zombie/Lua/MapObjects")) {
                try (var resource = zip.getInputStream(zip.getEntry(name + ".class"))) {
                    byte[] changed = transformer.transform(null, name, null, null, resource.readAllBytes());
                    assertNotNull(changed, name);
                    assertNull(transformer.transform(null, name, null, null, changed), "Repeated transform");
                    ClassNode node = new ClassNode();
                    new ClassReader(changed).accept(node, 0);
                    int filenameComparisons = 0;
                    int nameComparisons = 0;
                    for (var method : node.methods) {
                        if (!"reroute".equals(method.name)) continue;
                        for (var instruction : method.instructions) {
                            if (instruction instanceof MethodInsnNode call) {
                                if ("sameSourceFile".equals(call.name)) filenameComparisons++;
                                if ("java/lang/String".equals(call.owner) && "equals".equals(call.name)) nameComparisons++;
                            }
                        }
                    }
                    assertEquals(1, filenameComparisons, name);
                    assertEquals(1, nameComparisons, name);
                }
            }
        }
    }
}
