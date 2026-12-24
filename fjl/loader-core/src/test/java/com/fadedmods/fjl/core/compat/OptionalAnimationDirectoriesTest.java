package com.fadedmods.fjl.core.compat;

import com.fadedmods.fjl.core.log.FJLLoggerImpl;
import org.junit.jupiter.api.Test;
import org.junit.jupiter.api.io.TempDir;
import org.objectweb.asm.ClassReader;
import org.objectweb.asm.tree.ClassNode;
import org.objectweb.asm.tree.MethodInsnNode;
import java.nio.file.*;
import java.nio.file.attribute.BasicFileAttributes;
import java.util.ArrayList;
import java.util.List;
import java.util.zip.ZipFile;
import static org.junit.jupiter.api.Assertions.*;

class OptionalAnimationDirectoriesTest {
    @TempDir Path temp;

    @Test void absentModCollectionsAreEmptyWithoutVisitorErrors() throws Exception {
        List<Path> failures = new ArrayList<>();
        var visitor = new SimpleFileVisitor<Path>() {
            @Override public FileVisitResult visitFileFailed(Path path, java.io.IOException error) {
                failures.add(path); return FileVisitResult.CONTINUE;
            }
        };
        for (String build : List.of("common", "42", "42.20")) {
            for (String name : List.of("AnimSets", "actiongroups")) {
                Path path = temp.resolve("mod").resolve(build).resolve("media").resolve(name);
                assertEquals(path, OptionalAnimationDirectories.walkFileTree(path, visitor));
            }
        }
        assertTrue(failures.isEmpty());
    }

    @Test void presentDirectoriesStillLoadRealXmlFiles() throws Exception {
        Path path = temp.resolve("mod/42/media/AnimSets");
        Files.createDirectories(path);
        Path xml = Files.writeString(path.resolve("state.xml"), "<state/>");
        List<Path> found = new ArrayList<>();
        OptionalAnimationDirectories.walkFileTree(path, new SimpleFileVisitor<>() {
            @Override public FileVisitResult visitFile(Path file, BasicFileAttributes attrs) {
                found.add(file); return FileVisitResult.CONTINUE;
            }
        });
        assertEquals(List.of(xml), found);
    }

    @Test void missingBaseAssetsAndOtherDirectoriesRetainTheirErrors() throws Exception {
        List<Path> failures = new ArrayList<>();
        var visitor = new SimpleFileVisitor<Path>() {
            @Override public FileVisitResult visitFileFailed(Path path, java.io.IOException error) {
                assertInstanceOf(NoSuchFileException.class, error);
                failures.add(path); return FileVisitResult.CONTINUE;
            }
        };
        for (String rel : List.of("game/media/AnimSets", "mod/42/media/textures")) {
            OptionalAnimationDirectories.walkFileTree(temp.resolve(rel), visitor);
        }
        assertEquals(2, failures.size());
    }

    @Test void installedEnginePatchChangesOnlyOptionalCollectionWalker() throws Exception {
        String configured = System.getenv("PZ_GAME_DIR");
        org.junit.jupiter.api.Assumptions.assumeTrue(configured != null && !configured.isBlank(), "PZ_GAME_DIR required");
        Path jar = Path.of(configured).resolve("projectzomboid.jar");
        org.junit.jupiter.api.Assumptions.assumeTrue(Files.isRegularFile(jar), "projectzomboid.jar required");
        byte[] original;
        try (ZipFile zip = new ZipFile(jar.toFile())) {
            original = zip.getInputStream(zip.getEntry(OptionalAnimationDirectoriesTransformer.TARGET + ".class")).readAllBytes();
        }
        var transformer = new OptionalAnimationDirectoriesTransformer(FJLLoggerImpl.bootstrap(false));
        byte[] changed = transformer.apply(original);
        assertNotNull(changed, "Configured engine walker must match the compatibility patch");
        ClassNode node = new ClassNode(); new ClassReader(changed).accept(node, 0);
        int replaced = 0;
        for (var method : node.methods) for (var instruction : method.instructions) {
            if (instruction instanceof MethodInsnNode call
                    && call.owner.equals("com/fadedmods/fjl/core/compat/OptionalAnimationDirectories")) {
                assertEquals("searchFolders", method.name); replaced++;
            }
        }
        assertEquals(1, replaced);
        assertNull(transformer.apply(changed), "A repeated transform must be idempotent");
    }
}
