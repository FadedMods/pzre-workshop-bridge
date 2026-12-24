package com.fadedmods.fjl.core.compat.zombiebuddy;

import com.fadedmods.fjl.core.discovery.DiscoveredPlugin;
import net.bytebuddy.dynamic.ClassFileLocator;
import net.bytebuddy.dynamic.loading.ByteArrayClassLoader;
import org.junit.jupiter.api.Test;
import org.junit.jupiter.api.condition.EnabledIfEnvironmentVariable;
import org.junit.jupiter.api.io.TempDir;
import org.objectweb.asm.*;

import java.net.URLClassLoader;
import java.nio.file.Files;
import java.nio.file.Path;
import java.util.LinkedHashMap;
import java.util.List;
import java.util.Map;
import java.util.jar.JarEntry;
import java.util.jar.JarOutputStream;

import static org.junit.jupiter.api.Assertions.*;

class ZombieBuddyHopOverItTest {
    private static final String TARGET = "zombie.pathfind.nativeCode.SquareUpdateTask";
    private static final String SQUARE = "zombie.iso.IsoGridSquare";
    private static final String ADVICE = "com.hopoverit.HOI_Patch_Rerouting";
    private static final String PATCH = "Lme/zed_0xff/zombie_buddy/Patch";
    @TempDir Path temporary;

    @Test void unknownHopAdviceCannotNarrowTheGamesLongReturn() throws Exception {
        ClassWriter writer = new ClassWriter(0);
        writer.visit(Opcodes.V17, Opcodes.ACC_PUBLIC, ADVICE.replace('.', '/'), null, "java/lang/Object", null);
        AnnotationVisitor patch = writer.visitAnnotation(PATCH + ";", true);
        patch.visit("className", TARGET); patch.visit("methodName", "getBits"); patch.visitEnd();
        MethodVisitor exit = writer.visitMethod(Opcodes.ACC_PUBLIC | Opcodes.ACC_STATIC, "exit",
                "(Lzombie/iso/IsoGridSquare;I)V", null, null);
        exit.visitAnnotation(PATCH + "$OnExit;", true).visitEnd();
        AnnotationVisitor argument = exit.visitParameterAnnotation(0, PATCH + "$Argument;", true);
        argument.visit("value", 0); argument.visitEnd();
        AnnotationVisitor result = exit.visitParameterAnnotation(1, PATCH + "$Return;", true);
        result.visit("readOnly", false); result.visitEnd();
        exit.visitCode(); exit.visitInsn(Opcodes.RETURN); exit.visitMaxs(0, 2); exit.visitEnd(); writer.visitEnd();
        DiscoveredPlugin plugin = fixture(writer.toByteArray());
        Map<String, byte[]> game = gameClasses(true);
        ZombieBuddyJar jar = ZombieBuddyJar.read(plugin, resourceLoader(game));
        assertFalse(jar.compatibilityNotes.contains(ZombieBuddyProfiles.HOP_BITS_NOTE));
        IllegalStateException failure = assertThrows(IllegalStateException.class, () -> patch(jar, game));
        assertTrue(failure.getMessage().contains("Cannot assign long to int"), failure.getMessage());
    }

    @Test
    @EnabledIfEnvironmentVariable(named = "FJL_TEST_WORKSHOP_ROOT", matches = ".+")
    void auditedHopAdvicePreservesWideFlagsAndOlderIntTargets() throws Exception {
        DiscoveredPlugin plugin = installedHop();
        for (boolean wide : List.of(false, true)) {
            Map<String, byte[]> game = gameClasses(wide);
            ZombieBuddyJar jar = ZombieBuddyJar.read(plugin, resourceLoader(game));
            assertEquals(wide, jar.compatibilityNotes.contains(ZombieBuddyProfiles.HOP_BITS_NOTE));
            assertEquals(wide ? "hopoverit-path-bits64-v1" : "standard", jar.profile);
            ClassLoader loader = resourceLoader(patch(jar, game));
            Class<?> target = loader.loadClass(TARGET);
            Class<?> advice = loader.loadClass(ADVICE);
            var getBits = target.getMethod("getBits", loader.loadClass(SQUARE));
            var input = target.getField("bits");
            var enabled = advice.getField("enabled");
            var adviceRan = advice.getField("adviceRan");
            long upper = wide ? 0xf123456780000000L : 0x80000000L;
            for (long low : new long[]{0L, 1L, 1024L, 1025L}) {
                long initial = upper | low;
                long expected = (initial & 1025L) == 1024L
                        ? (initial | 8192L | 16384L | 131072L) & ~1024L : initial;
                if (wide) input.setLong(null, initial); else input.setInt(null, (int) initial);
                enabled.setBoolean(null, true); adviceRan.setBoolean(null, false);
                assertEquals(wide ? expected : (long) (int) expected,
                        ((Number) getBits.invoke(null, new Object[]{null})).longValue());
                assertTrue(adviceRan.getBoolean(null));
                enabled.setBoolean(null, false); adviceRan.setBoolean(null, false);
                assertEquals(wide ? initial : (long) (int) initial,
                        ((Number) getBits.invoke(null, new Object[]{null})).longValue());
                assertTrue(adviceRan.getBoolean(null), "Disabled rerouting still reports that the advice ran");
            }
        }
    }

    @Test
    @EnabledIfEnvironmentVariable(named = "FJL_TEST_WORKSHOP_ROOT", matches = ".+")
    @EnabledIfEnvironmentVariable(named = "FJL_TEST_GAME_ROOT", matches = ".+")
    void completeAuditedHopModPassesAdmissionAgainstTheActualGameWithoutInitializingIt() throws Exception {
        Path game = Path.of(System.getenv("FJL_TEST_GAME_ROOT"));
        try (URLClassLoader resources = new URLClassLoader(new java.net.URL[]{
                game.resolve("projectzomboid.jar").toUri().toURL()}, getClass().getClassLoader())) {
            DiscoveredPlugin plugin = installedHop();
            Map<String,Object> report = ZombieBuddyInspector.inspect(plugin, resources);
            assertEquals(2, report.get("patchCount"));
            assertEquals(true, report.get("main"));
            assertEquals("hopoverit-path-bits64-v1", report.get("profile"));
            ZombieBuddyJar jar = ZombieBuddyJar.read(plugin, resources);
            assertTrue(jar.compatibilityNotes.contains(ZombieBuddyProfiles.HOP_BITS_NOTE));
            try (ClassFileLocator locator = new ClassFileLocator.Compound(new ClassFileLocator.Simple(jar.classes),
                    ClassFileLocator.ForClassLoader.of(resources))) {
                byte[] target = locator.locate(TARGET).resolve();
                assertNotNull(ZombieBuddyRuntime.compilePatches(TARGET, target,
                        jar.patches.stream().filter(p -> p.targetClass().equals(TARGET)).toList(), locator, null));
            }
        }
    }

    private DiscoveredPlugin installedHop() throws Exception {
        return ZombieBuddyDiscovery.discover(Path.of(System.getenv("FJL_TEST_WORKSHOP_ROOT"))
                .resolve("3793875056/mods/HopOverIt"), "hop-test", "42.21.0");
    }

    private DiscoveredPlugin fixture(byte[] bytes) throws Exception {
        Files.createDirectories(temporary.resolve("42/media/java"));
        Files.writeString(temporary.resolve("42/mod.info"),
                "id=HopOverIt\njavaPkgName=com.hopoverit\njavaJarFile=media/java/HopOverIt.jar\n");
        try (JarOutputStream jar = new JarOutputStream(Files.newOutputStream(temporary.resolve("42/media/java/HopOverIt.jar")))) {
            jar.putNextEntry(new JarEntry(ADVICE.replace('.', '/') + ".class"));
            jar.write(bytes); jar.closeEntry();
        }
        return ZombieBuddyDiscovery.discover(temporary, "hop-fixture", "42.21.0");
    }

    private Map<String, byte[]> patch(ZombieBuddyJar jar, Map<String, byte[]> game) throws Exception {
        Map<String, byte[]> definitions = new LinkedHashMap<>(game);
        definitions.putAll(jar.classes);
        try (ClassFileLocator locator = new ClassFileLocator.Compound(new ClassFileLocator.Simple(definitions),
                ClassFileLocator.ForClassLoader.of(getClass().getClassLoader()))) {
            definitions.put(TARGET, ZombieBuddyRuntime.compilePatches(TARGET, game.get(TARGET),
                    jar.patches.stream().filter(p -> p.targetClass().equals(TARGET)).toList(), locator, null));
        }
        return definitions;
    }

    private ClassLoader resourceLoader(Map<String, byte[]> definitions) {
        return new ByteArrayClassLoader.ChildFirst(getClass().getClassLoader(), definitions,
                ByteArrayClassLoader.PersistenceHandler.MANIFEST);
    }

    private static Map<String, byte[]> gameClasses(boolean wide) {
        ClassWriter square = new ClassWriter(0);
        square.visit(Opcodes.V17, Opcodes.ACC_PUBLIC, SQUARE.replace('.', '/'), null, "java/lang/Object", null);
        square.visitEnd();
        ClassWriter target = new ClassWriter(0);
        target.visit(Opcodes.V17, Opcodes.ACC_PUBLIC, TARGET.replace('.', '/'), null, "java/lang/Object", null);
        String bits = wide ? "J" : "I";
        if (wide) for (var flag : Map.of("BIT_SOLID", 1L, "BIT_SOLID_TRANS", 1024L, "BIT_CAN_PATH_W", 8192L,
                "BIT_CAN_PATH_N", 16384L, "BIT_THUMPABLE", 131072L).entrySet())
            target.visitField(Opcodes.ACC_PRIVATE | Opcodes.ACC_STATIC | Opcodes.ACC_FINAL,
                    flag.getKey(), "J", null, flag.getValue()).visitEnd();
        target.visitField(Opcodes.ACC_PUBLIC | Opcodes.ACC_STATIC, "bits", bits, null, null).visitEnd();
        MethodVisitor getBits = target.visitMethod(Opcodes.ACC_PUBLIC | Opcodes.ACC_STATIC, "getBits",
                "(Lzombie/iso/IsoGridSquare;)" + bits, null, null);
        getBits.visitCode();
        getBits.visitFieldInsn(Opcodes.GETSTATIC, TARGET.replace('.', '/'), "bits", bits);
        getBits.visitInsn(wide ? Opcodes.LRETURN : Opcodes.IRETURN);
        getBits.visitMaxs(wide ? 2 : 1, 1); getBits.visitEnd(); target.visitEnd();
        return Map.of(SQUARE, square.toByteArray(), TARGET, target.toByteArray());
    }
}
