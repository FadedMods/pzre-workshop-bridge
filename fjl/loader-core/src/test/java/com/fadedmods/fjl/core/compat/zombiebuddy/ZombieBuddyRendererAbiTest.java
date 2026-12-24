package com.fadedmods.fjl.core.compat.zombiebuddy;

import com.fadedmods.fjl.core.discovery.DiscoveredPlugin;
import me.zed_0xff.zombie_buddy.Accessor;
import me.zed_0xff.zombie_buddy.annotations.Patch;
import net.bytebuddy.dynamic.ClassFileLocator;
import net.bytebuddy.dynamic.loading.ByteArrayClassLoader;
import org.junit.jupiter.api.Test;
import org.junit.jupiter.api.condition.EnabledIfEnvironmentVariable;
import org.junit.jupiter.api.io.TempDir;
import org.objectweb.asm.*;

import java.io.IOException;
import java.io.ByteArrayOutputStream;
import java.io.PrintStream;
import java.lang.reflect.Field;
import java.lang.reflect.InvocationTargetException;
import java.nio.file.Files;
import java.nio.file.Path;
import java.nio.charset.StandardCharsets;
import java.util.LinkedHashMap;
import java.util.List;
import java.util.Map;
import java.util.jar.JarEntry;
import java.util.jar.JarOutputStream;

import static org.junit.jupiter.api.Assertions.*;

class ZombieBuddyRendererAbiTest {
    @TempDir Path temporary;
    private int fixtureSequence;
    private static final String API = "Lme/zed_0xff/zombie_buddy/Patch";
    private static final String TARGET = "renderer.fixture.Target";

    private static class Parent {
        private int oldCount = 3;
        private static String label = "before";
        private String privateName() { return "parent"; }
        private String overloaded(int value) { return "int:" + value; }
        private String overloaded(String value) { return "str:" + value; }
        private void fails() { throw new IllegalStateException("expected"); }
    }
    private static final class Child extends Parent {}

    @Test void legacyAccessorPreservesHierarchyFallbackStaticAndFailureContracts() throws Exception {
        Child value = new Child();
        Field count = Accessor.findField(Child.class, "renamed", "oldCount");
        assertNotNull(count);
        assertEquals(3, Accessor.tryGet(value, count, -1));
        assertTrue(Accessor.trySet(value, count, 9));
        assertEquals(9, Accessor.tryGet(value, "oldCount", -1));
        assertEquals(-1, Accessor.tryGet(null, count, -1));
        assertFalse(Accessor.trySet(null, count, 10));
        assertFalse(Accessor.trySet(value, count, "not a number"));
        assertEquals("before", Accessor.tryGet(Child.class, "label", "missing"));
        Field label = Accessor.findField(Child.class, "label");
        assertTrue(Accessor.trySet(null, label, "after"));
        assertEquals("after", Accessor.tryGet(null, label, "missing"));
        assertEquals("int:4", Accessor.callExact(value, "overloaded", new Class<?>[]{int.class}, 4));
        assertEquals("str:four", Accessor.callExact(value, "overloaded", new Class<?>[]{String.class}, "four"));
        assertNotNull(Accessor.findNoArgMethod(Child.class, "privateName"));
        assertNull(Accessor.findNoArgMethod(Child.class, "absent"));
        assertThrows(NoSuchMethodException.class, () -> Accessor.callExact(value, "absent", null));
        assertInstanceOf(IllegalStateException.class,
                assertThrows(InvocationTargetException.class, () -> Accessor.callExact(value, "fails", null)).getCause());
        assertSame(String.class, Accessor.findClass("missing.NoSuchClass", "java/lang/String"));
        assertNull(Accessor.findClass("missing.NoSuchClass"));
    }

    @Test void legacyRuntimeTypeDelegationExecutesDynamicReturnAndKeepsPatchReflection() throws Exception {
        String adviceName = "fixture.renderer.Replacement";
        DiscoveredPlugin plugin = write(adviceName, replacement(adviceName, TARGET, false));
        ZombieBuddyJar jar = ZombieBuddyJar.read(plugin);
        byte[] target = target();
        Map<String, byte[]> definitions = new LinkedHashMap<>(jar.classes);
        ClassFileLocator locator = new ClassFileLocator.Compound(new ClassFileLocator.Simple(definitions),
                ClassFileLocator.ForClassLoader.of(getClass().getClassLoader()));
        definitions.put(TARGET, ZombieBuddyRuntime.compilePatches(TARGET, target, jar.patches, locator, null));
        ClassLoader loader = new ByteArrayClassLoader.ChildFirst(getClass().getClassLoader(), definitions,
                ByteArrayClassLoader.PersistenceHandler.MANIFEST);
        Class<?> type = loader.loadClass(TARGET);
        assertEquals("replacement", type.getMethod("value", String.class).invoke(type.getConstructor().newInstance(), "original"));
        Patch annotation = loader.loadClass(adviceName).getAnnotation(Patch.class);
        assertNotNull(annotation, "Main.getAnnotation(Patch.class) must still resolve after translation");
        assertEquals(TARGET, annotation.className());
        assertFalse(annotation.isAdvice());
    }

    @Test void runtimeTypeParameterIsNotMistakenForAnArgumentSource() throws Exception {
        String adviceName = "fixture.renderer.Replacement";
        ZombieBuddyJar jar = ZombieBuddyJar.read(write(adviceName, replacement(adviceName, TARGET, true)));
        assertEquals(1, jar.patches.getFirst().signatures().getFirst().arguments().size());
        Map<String, byte[]> definitions = new LinkedHashMap<>(jar.classes);
        ClassFileLocator locator = new ClassFileLocator.Compound(new ClassFileLocator.Simple(definitions),
                ClassFileLocator.ForClassLoader.of(getClass().getClassLoader()));
        definitions.put(TARGET, ZombieBuddyRuntime.compilePatches(TARGET, target(), jar.patches, locator, null));
        ClassLoader loader = new ByteArrayClassLoader.ChildFirst(getClass().getClassLoader(), definitions,
                ByteArrayClassLoader.PersistenceHandler.MANIFEST);
        Class<?> type = loader.loadClass(TARGET);
        assertEquals("replacement", type.getMethod("value", String.class).invoke(type.getConstructor().newInstance(), "original"));
    }

    @Test void legacyRuntimeTypeAdviceUsesTheForksReceiverAndSkipContract() throws Exception {
        String name = "fixture.renderer.SkipAdvice";
        ClassWriter writer = new ClassWriter(0);
        writer.visit(Opcodes.V17, Opcodes.ACC_PUBLIC, name.replace('.', '/'), null, "java/lang/Object", null);
        AnnotationVisitor patch = writer.visitAnnotation(API + ";", true);
        patch.visit("className", TARGET); patch.visit("methodName", "value"); patch.visitEnd();
        MethodVisitor method = writer.visitMethod(Opcodes.ACC_PUBLIC | Opcodes.ACC_STATIC, "enter", "(Ljava/lang/Object;)Z", null, null);
        method.visitAnnotation(API + "$RuntimeType;", true).visitEnd();
        AnnotationVisitor enter = method.visitAnnotation(API + "$OnEnter;", true);
        enter.visit("skipOn", true); enter.visitEnd();
        method.visitParameterAnnotation(0, API + "$This;", true).visitEnd();
        method.visitCode(); method.visitInsn(Opcodes.ICONST_1); method.visitInsn(Opcodes.IRETURN);
        method.visitMaxs(1, 1); method.visitEnd(); writer.visitEnd();
        ZombieBuddyJar jar = ZombieBuddyJar.read(write(name, writer.toByteArray()));
        Map<String, byte[]> definitions = new LinkedHashMap<>(jar.classes);
        ClassFileLocator locator = new ClassFileLocator.Compound(new ClassFileLocator.Simple(definitions),
                ClassFileLocator.ForClassLoader.of(getClass().getClassLoader()));
        definitions.put(TARGET, ZombieBuddyRuntime.compilePatches(TARGET, target(), jar.patches, locator, null));
        ClassLoader loader = new ByteArrayClassLoader.ChildFirst(getClass().getClassLoader(), definitions,
                ByteArrayClassLoader.PersistenceHandler.MANIFEST);
        Class<?> type = loader.loadClass(TARGET);
        assertNull(type.getMethod("value", String.class).invoke(type.getConstructor().newInstance(), "original"));
    }

    @Test void translationAllowsOwnedModAndFmodTargetsButStillRejectsLoaderAndJvmTargets() throws Exception {
        ZombieBuddyJar.validateTargetName("viewpoint.render.ModelPass");
        ZombieBuddyJar.validateTargetName("com.pavelvoronin.pz3d.Enclosure");
        ZombieBuddyJar.validateTargetName("fmod.fmod.SoundListener");
        for (String name : List.of("java.lang.Thread", "me.zed_0xff.zombie_buddy.Loader",
                "com.fadedmods.fjl.core.LoaderEngine", "org.spongepowered.asm.mixin.MixinEnvironment")) {
            assertTrue(assertThrows(IOException.class, () -> ZombieBuddyJar.validateTargetName(name))
                    .getMessage().contains("Protected"));
        }
    }

    @Test void unknownInstrumentationProbeCannotReceiveTheAuditedOptionalException() throws Exception {
        String name = "com.pavelvoronin.pz3d.ChunkProbe";
        ClassWriter writer = new ClassWriter(0);
        writer.visit(Opcodes.V17, Opcodes.ACC_PUBLIC, name.replace('.', '/'), null, "java/lang/Object", null);
        MethodVisitor method = writer.visitMethod(Opcodes.ACC_PUBLIC | Opcodes.ACC_STATIC, "install", "()V", null, null);
        method.visitCode();
        method.visitLdcInsn(Type.getObjectType("me/zed_0xff/zombie_buddy/Loader"));
        method.visitInsn(Opcodes.POP); method.visitInsn(Opcodes.RETURN); method.visitMaxs(1, 0); method.visitEnd();
        writer.visitEnd();
        DiscoveredPlugin plugin = write(name, writer.toByteArray());
        assertTrue(assertThrows(IllegalArgumentException.class, () -> ZombieBuddyJar.read(plugin))
                .getMessage().contains("Unsupported ZombieBuddy API type"));
    }

    @Test
    @EnabledIfEnvironmentVariable(named = "FJL_TEST_WORKSHOP_ROOT", matches = ".+")
    void auditedInstalledProbesExecuteTheirOptionalPathWithoutLoaderOrGameClasses() throws Exception {
        Path workshop = Path.of(System.getenv("FJL_TEST_WORKSHOP_ROOT"));
        for (String relative : List.of("3807334881/mods/pz3d", "3808577768/mods/PZ3DTextureChanger")) {
            DiscoveredPlugin plugin = ZombieBuddyDiscovery.discover(workshop.resolve(relative), "probe-fixture", "42.21.0");
            ZombieBuddyJar jar = ZombieBuddyJar.read(plugin);
            org.junit.jupiter.api.Assumptions.assumeTrue(jar.compatibilityNotes.contains(ZombieBuddyProfiles.OPTIONAL_PROBE_NOTE),
                    "Exact audited PZ3D ChunkProbe revision required; installed Workshop artifact has changed");
            if (relative.contains("PZ3DTextureChanger")) {
                assertTrue(jar.compatibilityNotes.contains(ZombieBuddyProfiles.DISABLED_DISTANCE_NOTE));
                assertTrue(jar.classes.containsKey("com.pavelvoronin.pz3d.ZBF_Patch_IsoChunkMap"));
                assertFalse(jar.patches.stream().anyMatch(p -> p.adviceClass().equals("com.pavelvoronin.pz3d.ZBF_Patch_IsoChunkMap")));
            }
            String name = "com.pavelvoronin.pz3d.ChunkProbe";
            byte[] bytes = jar.classes.get(name);
            assertFalse(new String(bytes, StandardCharsets.ISO_8859_1).contains("me/zed_0xff/zombie_buddy/Loader"));
            Map<String, byte[]> probeClasses = new LinkedHashMap<>();
            jar.classes.forEach((className, definition) -> {
                if (className.equals(name) || className.startsWith(name + "$")) probeClasses.put(className, definition);
            });
            ClassLoader loader = new ByteArrayClassLoader.ChildFirst(getClass().getClassLoader(), probeClasses,
                    ByteArrayClassLoader.PersistenceHandler.MANIFEST);
            ByteArrayOutputStream message = new ByteArrayOutputStream();
            PrintStream previous = System.out;
            try (PrintStream capture = new PrintStream(message, true, StandardCharsets.UTF_8)) {
                System.setOut(capture);
                loader.loadClass(name).getMethod("install").invoke(null);
            } finally { System.setOut(previous); }
            assertTrue(message.toString(StandardCharsets.UTF_8).contains(ZombieBuddyProfiles.OPTIONAL_PROBE_NOTE));
        }
    }

    private DiscoveredPlugin write(String name, byte[] bytes) throws Exception {
        Path root = temporary.resolve("mod-" + fixtureSequence++);
        Files.createDirectories(root.resolve("42/media/java"));
        String pkg = name.substring(0, name.lastIndexOf('.'));
        Files.writeString(root.resolve("42/mod.info"), "id=pz3d\njavaPkgName=" + pkg + "\njavaJarFile=media/java/Fixture.jar\n");
        try (JarOutputStream output = new JarOutputStream(Files.newOutputStream(root.resolve("42/media/java/Fixture.jar")))) {
            output.putNextEntry(new JarEntry(name.replace('.', '/') + ".class"));
            output.write(bytes); output.closeEntry();
        }
        return ZombieBuddyDiscovery.discover(root, "renderer-test");
    }

    private static byte[] replacement(String name, String target, boolean parameterRuntimeType) {
        ClassWriter writer = new ClassWriter(0);
        writer.visit(Opcodes.V17, Opcodes.ACC_PUBLIC, name.replace('.', '/'), null, "java/lang/Object", null);
        AnnotationVisitor patch = writer.visitAnnotation(API + ";", true);
        patch.visit("className", target); patch.visit("methodName", "value"); patch.visit("isAdvice", false); patch.visitEnd();
        MethodVisitor method = writer.visitMethod(Opcodes.ACC_PUBLIC | Opcodes.ACC_STATIC, "value",
                "(Ljava/lang/Object;)Ljava/lang/Object;", null, null);
        method.visitAnnotation(API + "$RuntimeType;", true).visitEnd();
        if (parameterRuntimeType) method.visitParameterAnnotation(0, API + "$RuntimeType;", true).visitEnd();
        method.visitCode(); method.visitLdcInsn("replacement"); method.visitInsn(Opcodes.ARETURN);
        method.visitMaxs(1, 1); method.visitEnd(); writer.visitEnd();
        return writer.toByteArray();
    }

    private static byte[] target() {
        ClassWriter writer = new ClassWriter(0);
        writer.visit(Opcodes.V17, Opcodes.ACC_PUBLIC, TARGET.replace('.', '/'), null, "java/lang/Object", null);
        MethodVisitor ctor = writer.visitMethod(Opcodes.ACC_PUBLIC, "<init>", "()V", null, null);
        ctor.visitCode(); ctor.visitVarInsn(Opcodes.ALOAD, 0);
        ctor.visitMethodInsn(Opcodes.INVOKESPECIAL, "java/lang/Object", "<init>", "()V", false);
        ctor.visitInsn(Opcodes.RETURN); ctor.visitMaxs(1, 1); ctor.visitEnd();
        MethodVisitor method = writer.visitMethod(Opcodes.ACC_PUBLIC, "value", "(Ljava/lang/String;)Ljava/lang/String;", null, null);
        method.visitCode(); method.visitVarInsn(Opcodes.ALOAD, 1); method.visitInsn(Opcodes.ARETURN);
        method.visitMaxs(1, 2); method.visitEnd(); writer.visitEnd();
        return writer.toByteArray();
    }
}
