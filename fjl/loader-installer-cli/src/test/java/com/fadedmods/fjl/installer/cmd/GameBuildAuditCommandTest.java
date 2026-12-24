package com.fadedmods.fjl.installer.cmd;

import com.fadedmods.fjl.transform.compat.GameJarDiff;
import org.junit.jupiter.api.Test;
import org.junit.jupiter.api.io.TempDir;
import org.objectweb.asm.ClassWriter;
import org.objectweb.asm.Opcodes;

import java.nio.file.Files;
import java.nio.file.Path;
import java.util.List;
import java.util.Map;
import java.util.jar.JarEntry;
import java.util.jar.JarOutputStream;

import static org.junit.jupiter.api.Assertions.assertEquals;

class GameBuildAuditCommandTest {
    @TempDir Path root;

    @Test
    void reportsDescriptorChangesEvenWhenBuildIdentityIsUnavailable() throws Exception {
        Path baseline = root.resolve("baseline.jar");
        writeFixture(baseline, "()I");
        writeFixture(root.resolve("projectzomboid.jar"), "()Z");

        var result = new GameBuildAuditCommand().execute(Map.of(
                "game-dir", root.toString(), "baseline-jar", baseline.toString()));
        assertEquals(6, result.getCode());
        assertEquals("unknown", result.getDetails().get("build"));
        var diff = (GameJarDiff.Report) result.getDetails().get("stockJavaDiff");
        assertEquals(List.of("zombie/Fixture"), diff.changedClasses());
        var changed = diff.structuralChanges().getFirst();
        assertEquals(List.of("value()I"), changed.removedMembers());
        assertEquals(List.of("value()Z"), changed.addedMembers());
    }

    private static void writeFixture(Path file, String descriptor) throws Exception {
        String name = "zombie/Fixture";
        ClassWriter writer = new ClassWriter(0);
        writer.visit(Opcodes.V25, Opcodes.ACC_PUBLIC | Opcodes.ACC_ABSTRACT, name, null, "java/lang/Object", null);
        writer.visitMethod(Opcodes.ACC_PUBLIC | Opcodes.ACC_ABSTRACT, "value", descriptor, null, null).visitEnd();
        writer.visitEnd();
        try (var jar = new JarOutputStream(Files.newOutputStream(file))) {
            jar.putNextEntry(new JarEntry(name + ".class"));
            jar.write(writer.toByteArray());
        }
    }
}
