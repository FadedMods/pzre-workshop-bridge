package com.fadedmods.fjl.core.compat.zombiebuddy;

import com.fadedmods.fjl.core.discovery.DiscoveredPlugin;
import com.fadedmods.fjl.core.discovery.PluginDiscovery;
import com.fadedmods.fjl.core.log.FJLLoggerImpl;
import net.bytebuddy.dynamic.ClassFileLocator;
import net.bytebuddy.dynamic.loading.ByteArrayClassLoader;
import org.junit.jupiter.api.Test;
import org.junit.jupiter.api.io.TempDir;
import org.objectweb.asm.*;
import org.objectweb.asm.commons.ClassRemapper;
import org.objectweb.asm.commons.Remapper;

import java.io.IOException;
import java.lang.instrument.Instrumentation;
import java.lang.reflect.Proxy;
import java.nio.file.Files;
import java.nio.file.Path;
import java.util.*;
import java.util.jar.JarEntry;
import java.util.jar.JarOutputStream;

import static org.junit.jupiter.api.Assertions.*;

class ZombieBuddyCompatibilityTest {
    @TempDir Path temporary;
    private static final String TARGET = "zombie.fjlcompat.Target";

    @Test void discoversWorkshopMetadataWithMergedCommonJarAndRetainsOwner() throws Exception {
        Path root = temporary.resolve("workshop/1234/mods/Community");
        writeFixture(root, false);
        List<DiscoveredPlugin> all = new PluginDiscovery(FJLLoggerImpl.bootstrap(false)).discover(
                null, null, List.of(), null, List.of(temporary.resolve("workshop")));
        assertEquals(1, all.size());
        assertTrue(all.getFirst().isZombieBuddy());
        assertFalse(all.getFirst().isAlwaysEnabled());
        assertEquals("CommunityWorkshopMod", all.getFirst().getZombieBuddyMetadata().modId());
        assertEquals(root.resolve("common/media/java/Community.jar").toAbsolutePath(), all.getFirst().getJarPath());
        assertEquals(64, all.getFirst().getSha256().length());
    }

    @Test void executesArgumentReturnSkipStrictOverloadAndSharedHelperState() throws Exception {
        exercisePatch(false);
    }

    @Test void executesLegacyPatchPackageWithoutRecompilingTheJar() throws Exception {
        exercisePatch(true);
    }

    @Test void preservesDirectAdviceEnterArgumentAndReturnWithoutImplicitDoubleBinding() throws Exception {
        Path root = temporary.resolve("direct-advice");
        Files.createDirectories(root.resolve("42/media/java"));
        Files.writeString(root.resolve("42/mod.info"), "id=DirectAdvice\njavaPkgName=examples.zb\njavaJarFile=media/java/Direct.jar\n");
        String advice = "examples.zb.DirectAdviceBindings";
        try (JarOutputStream output = new JarOutputStream(Files.newOutputStream(root.resolve("42/media/java/Direct.jar")))) {
            output.putNextEntry(new JarEntry(advice.replace('.', '/') + ".class"));
            output.write(resource(advice));
            output.closeEntry();
        }
        DiscoveredPlugin plugin = ZombieBuddyDiscovery.discover(root, "test");
        ZombieBuddyJar jar = ZombieBuddyJar.read(plugin);
        ZombieBuddyRuntime runtime = runtime();
        runtime.validate(plugin);
        ClassFileLocator locator = new ClassFileLocator.Compound(new ClassFileLocator.Simple(jar.classes),
                ClassFileLocator.ForClassLoader.of(getClass().getClassLoader()));
        Map<String, byte[]> classes = new LinkedHashMap<>(jar.classes);
        classes.put(TARGET, runtime.apply(TARGET, resource(TARGET), jar.patches, locator, false));
        ClassLoader loader = new ByteArrayClassLoader.ChildFirst(getClass().getClassLoader(), classes,
                ByteArrayClassLoader.PersistenceHandler.MANIFEST);
        Class<?> type = loader.loadClass(TARGET);
        Object instance = type.getConstructor().newInstance();
        assertEquals(19, type.getMethod("value", int.class).invoke(instance, 3));
        assertEquals(-4, type.getMethod("value", int.class).invoke(instance, -2));
        assertEquals(2, type.getField("calls").get(instance), "The original body still runs once per invocation");
    }

    @Test void executesStaticDelegationWithReceiverCompactArgumentAndSharedState() throws Exception {
        String replacement = "examples.zb.StaticDelegation";
        Path root = temporary.resolve("delegation");
        writeSingleClassPlugin(root, replacement, resource(replacement));
        DiscoveredPlugin plugin = ZombieBuddyDiscovery.discover(root, "test");
        ZombieBuddyJar jar = ZombieBuddyJar.read(plugin);
        ZombieBuddyRuntime runtime = runtime();
        runtime.validate(plugin);
        ClassFileLocator locator = new ClassFileLocator.Compound(new ClassFileLocator.Simple(jar.classes),
                ClassFileLocator.ForClassLoader.of(getClass().getClassLoader()));
        Map<String, byte[]> classes = new LinkedHashMap<>(jar.classes);
        classes.put(TARGET, runtime.apply(TARGET, resource(TARGET), jar.patches, locator, false));
        ClassLoader loader = new ByteArrayClassLoader.ChildFirst(getClass().getClassLoader(), classes,
                ByteArrayClassLoader.PersistenceHandler.MANIFEST);
        Class<?> type = loader.loadClass(TARGET);
        Object instance = type.getConstructor().newInstance();
        assertEquals(103, type.getMethod("value", int.class).invoke(instance, 3));
        loader.loadClass(replacement).getField("enabled").setBoolean(null, false);
        assertEquals(3, type.getMethod("value", int.class).invoke(instance, 3));
        assertEquals(20, type.getField("calls").get(instance), "Only the replacement runs, once per invocation");
        assertEquals(8, type.getMethod("overload", int.class).invoke(instance, 8), "Unrelated methods remain unchanged");
    }

    @Test void refusesWritableDelegationBindingBeforeRegistration() throws Exception {
        String replacement = "examples.zb.StaticDelegation";
        var node = new org.objectweb.asm.tree.ClassNode();
        new ClassReader(resource(replacement)).accept(node, 0);
        var method = node.methods.stream().filter(m -> m.name.equals("value")).findFirst().orElseThrow();
        var binding = method.visibleParameterAnnotations[0].getFirst();
        binding.values = new ArrayList<>(List.of("readOnly", false));
        var writer = new ClassWriter(0); node.accept(writer);
        Path root = temporary.resolve("unsupported-delegation");
        writeSingleClassPlugin(root, replacement, writer.toByteArray());
        assertTrue(assertThrows(IOException.class, () -> runtime().validate(ZombieBuddyDiscovery.discover(root, "test")))
                .getMessage().contains("read-only"));
    }

    @Test void preMainHelperAloneDoesNotCountAsAnExecutableMod() throws Exception {
        Path root = temporary.resolve("helper-only");
        ClassWriter writer = new ClassWriter(0);
        writer.visit(Opcodes.V17, Opcodes.ACC_PUBLIC, "examples/zb/PreMain", null, "java/lang/Object", null);
        writer.visitEnd();
        writeSingleClassPlugin(root, "examples.zb.PreMain", writer.toByteArray());
        Files.writeString(root.resolve("42/mod.info"), "\njavaPreload=true\n", java.nio.file.StandardOpenOption.APPEND);
        assertTrue(assertThrows(IOException.class,
                () -> ZombieBuddyJar.read(ZombieBuddyDiscovery.discover(root, "test")))
                .getMessage().contains("No Main, @Patch or @Exposer.LuaClass"));
    }

    private static void writeSingleClassPlugin(Path root, String name, byte[] bytes) throws IOException {
        Files.createDirectories(root.resolve("42/media/java"));
        Files.writeString(root.resolve("42/mod.info"), "id=Replacement\njavaPkgName=examples.zb\njavaJarFile=media/java/Replacement.jar\n");
        try (JarOutputStream output = new JarOutputStream(Files.newOutputStream(root.resolve("42/media/java/Replacement.jar")))) {
            output.putNextEntry(new JarEntry(name.replace('.', '/') + ".class"));
            output.write(bytes); output.closeEntry();
        }
    }

    private void exercisePatch(boolean legacy) throws Exception {
        Path root = temporary.resolve("mod");
        writeFixture(root, legacy);
        DiscoveredPlugin plugin = ZombieBuddyDiscovery.discover(root, "test");
        ZombieBuddyJar jar = ZombieBuddyJar.read(plugin);
        assertEquals("Example.JavaApi", jar.luaClasses.get("examples.zb.CommunityMod"));
        ZombieBuddyRuntime runtime = runtime();
        runtime.validate(plugin);
        ClassFileLocator locator = new ClassFileLocator.Compound(new ClassFileLocator.Simple(jar.classes),
                ClassFileLocator.ForClassLoader.of(getClass().getClassLoader()));
        byte[] target = runtime.apply(TARGET, resource(TARGET), jar.patches, locator, false);
        Map<String, byte[]> classes = new LinkedHashMap<>(jar.classes);
        classes.put(TARGET, target);
        ClassLoader loader = new ByteArrayClassLoader.ChildFirst(getClass().getClassLoader(), classes,
                ByteArrayClassLoader.PersistenceHandler.MANIFEST);
        Class<?> type = loader.loadClass(TARGET);
        Object instance = type.getConstructor().newInstance();
        assertEquals(17, type.getMethod("value", int.class).invoke(instance, 2));
        assertEquals(1, type.getField("calls").get(instance));
        assertEquals(1, loader.loadClass("examples.zb.CommunityMod").getMethod("count").invoke(null));
        assertEquals(99, type.getMethod("skip").invoke(instance));
        assertEquals(1, type.getField("calls").get(instance), "skipOn must bypass the original body");
        assertEquals(101, type.getMethod("overload").invoke(instance));
        assertEquals(8, type.getMethod("overload", int.class).invoke(instance, 8), "strict matching must leave other overloads alone");
        assertEquals(20, type.getMethod("bound", int.class).invoke(instance, 3), "Alias, writable field, compact argument and VarHandle bindings must work together");
    }

    @Test void retransformsAlreadyLoadedModifiablePatchTarget() throws Exception {
        Path root = temporary.resolve("retransform");
        writeFixture(root, false);
        DiscoveredPlugin plugin = ZombieBuddyDiscovery.discover(root, "test");
        byte[] original = resource(TARGET);
        List<byte[]> patched = new ArrayList<>();
        ZombieBuddyRuntime[] holder = new ZombieBuddyRuntime[1];
        Instrumentation instrumentation = instrumentation(new Class<?>[]{zombie.fjlcompat.Target.class}, true, (type, bytes) -> {
            byte[] next = holder[0].transform(type.getClassLoader(), type.getName().replace('.', '/'), type, null, bytes);
            patched.add(next);
            return next;
        });
        holder[0] = new ZombieBuddyRuntime(instrumentation, FJLLoggerImpl.bootstrap(false), temporary.resolve("loader-retransform"));
        assertTrue(holder[0].preparationRefusals(List.of(plugin)).isEmpty());
        holder[0].prepare(plugin);
        assertEquals(1, patched.size());
        assertNotNull(patched.getFirst());
        assertFalse(Arrays.equals(original, patched.getFirst()));
    }

    @Test void refusesAlreadyLoadedPatchTargetThatCannotBeRetransformed() throws Exception {
        Path root = temporary.resolve("locked-target");
        writeFixture(root, false);
        DiscoveredPlugin plugin = ZombieBuddyDiscovery.discover(root, "test");
        ZombieBuddyRuntime runtime = new ZombieBuddyRuntime(
                instrumentation(new Class<?>[]{zombie.fjlcompat.Target.class}, false, (type, bytes) -> bytes),
                FJLLoggerImpl.bootstrap(false), temporary.resolve("loader-locked"));
        String reason = runtime.preparationRefusals(List.of(plugin)).get(plugin.getId());
        assertNotNull(reason);
        assertTrue(reason.contains("cannot be retransformed"));
        assertTrue(reason.contains(TARGET));
    }

    @Test void detectsDuplicateLoaderForEitherAgentOrderAndNativeOrJavaLaunchers() {
        assertTrue(ZombieBuddyRuntime.hasOtherAgent(List.of("-javaagent:FJL.jar", "-javaagent:C:/mods/ZombieBuddy.jar=verbose")));
        assertTrue(ZombieBuddyRuntime.hasOtherAgent(List.of("-javaagent:C:/mods/ZombieBuddy.jar", "-javaagent:FJL.jar")));
        assertTrue(ZombieBuddyRuntime.hasOtherAgent(List.of("-agentlib:zbNative")));
        assertTrue(ZombieBuddyRuntime.hasOtherAgent(List.of("-agentpath:E:/game/zbNative.dll")));
        assertFalse(ZombieBuddyRuntime.hasOtherAgent(List.of("-javaagent:MyZombieBuddyHelper.jar", "-Dzombiebuddy.jar=present")));
    }

    @Test void detectsRenamedUpstreamAgentFromManifestWithoutRejectingUnrelatedAgents() throws Exception {
        java.util.jar.Manifest manifest = new java.util.jar.Manifest();
        manifest.getMainAttributes().putValue("Manifest-Version", "1.0");
        manifest.getMainAttributes().putValue("Premain-Class", "me.zed_0xff.zombie_buddy.Loader");
        Path renamed = temporary.resolve("renamed upstream agent.jar");
        try (JarOutputStream ignored = new JarOutputStream(Files.newOutputStream(renamed), manifest)) { }
        assertTrue(ZombieBuddyRuntime.hasOtherAgent(List.of("-javaagent:\"" + renamed + "\"=verbose")));
        manifest.getMainAttributes().putValue("Premain-Class", "fixture.UnrelatedAgent");
        Path unrelated = temporary.resolve("unrelated.jar");
        try (JarOutputStream ignored = new JarOutputStream(Files.newOutputStream(unrelated), manifest)) { }
        assertFalse(ZombieBuddyRuntime.hasOtherAgent(List.of("-javaagent:" + unrelated)));
    }

    @Test void admitsPreloadMetadataButRejectsPathEscapeAndUnsupportedVersion() throws Exception {
        Path root = temporary.resolve("mod");
        writeFixture(root, false);
        Path info = root.resolve("42/mod.info");
        Files.writeString(info, Files.readString(info) + "\njavaPreload=true\n");
        assertTrue(ZombieBuddyJar.read(ZombieBuddyDiscovery.discover(root,"test")).preload);
        Files.writeString(info, "id=Community\njavaPkgName=examples.zb\njavaJarFile=../../../outside.jar\n");
        assertThrows(IOException.class, () -> ZombieBuddyDiscovery.discover(root, "test"));
        assertThrows(IOException.class, () -> ZombieBuddyJar.validateVersion("3.0.0", null));
        assertThrows(IOException.class, () -> ZombieBuddyJar.validateVersion(null, "2.2.0"));
    }

    @Test void dependencyFilterPreservesOtherRequirementsAndDoesNotPretendForUnknownMods() throws Exception {
        Path root = temporary.resolve("mod");
        writeFixture(root, false);
        DiscoveredPlugin plugin = ZombieBuddyDiscovery.discover(root, "test");
        ZombieBuddyRuntime runtime = runtime();
        runtime.installHooks(List.of(plugin));
        assertTrue(runtime.validateSelected(List.of(plugin)).isEmpty());
        ArrayList<String> original = new ArrayList<>(List.of("\\ZombieBuddy", "AnotherRequirement"));
        assertEquals(List.of("AnotherRequirement"), ZombieBuddyRuntime.filterRequirements(new Mod("CommunityWorkshopMod"), original));
        assertSame(original, ZombieBuddyRuntime.filterRequirements(new Mod("UnknownMod"), original));
        assertEquals(2, original.size(), "PZ metadata must not be mutated");
    }

    @Test void loadModsHookCoversArrayListAndListDescriptors() throws Exception {
        assertEquals(1, loadModsHookCalls(ZombieBuddyGameHooks.LOAD_MODS_ARRAY_LIST));
        assertEquals(1, loadModsHookCalls(ZombieBuddyGameHooks.LOAD_MODS_LIST));
    }

    private static int loadModsHookCalls(String descriptor) {
        ClassWriter writer = new ClassWriter(0);
        writer.visit(Opcodes.V17, Opcodes.ACC_PUBLIC, ZombieBuddyGameHooks.FILE_SYSTEM, null, "java/lang/Object", null);
        MethodVisitor method = writer.visitMethod(Opcodes.ACC_PUBLIC, "loadMods", descriptor, null, null);
        method.visitCode();
        method.visitInsn(Opcodes.RETURN);
        method.visitMaxs(0, 2);
        method.visitEnd();
        writer.visitEnd();
        byte[] transformed = new ZombieBuddyGameHooks(FJLLoggerImpl.bootstrap(false)).transform(
                null, ZombieBuddyGameHooks.FILE_SYSTEM, null, null, writer.toByteArray());
        assertNotNull(transformed);
        assertTrue(transformed.length > 8, "a missing loadMods hook must not replace the class with an empty file");
        int[] calls = {0};
        new ClassReader(transformed).accept(new ClassVisitor(Opcodes.ASM9) {
            @Override public MethodVisitor visitMethod(int access, String name, String desc, String signature, String[] exceptions) {
                if (!name.equals("loadMods") || !desc.equals(descriptor)) return null;
                return new MethodVisitor(Opcodes.ASM9) {
                    @Override public void visitMethodInsn(int opcode, String owner, String methodName, String methodDesc, boolean iface) {
                        if (methodName.equals("onLoadMods") && methodDesc.equals("(Ljava/util/List;)V")) calls[0]++;
                    }
                };
            }
        }, 0);
        return calls[0];
    }

    @Test void dependencyHookCoversDirectFieldChecksAndGetter() throws Exception {
        ClassWriter writer = new ClassWriter(0);
        writer.visit(Opcodes.V17, Opcodes.ACC_PUBLIC, ZombieBuddyGameHooks.MOD, null, "java/lang/Object", null);
        writer.visitField(Opcodes.ACC_PRIVATE, "require", "Ljava/util/ArrayList;", null, null).visitEnd();
        for (String method : List.of("getRequire", "isAvailableRequired")) {
            MethodVisitor mv = writer.visitMethod(Opcodes.ACC_PUBLIC, method, "()Ljava/util/ArrayList;", null, null);
            mv.visitCode(); mv.visitVarInsn(Opcodes.ALOAD, 0);
            mv.visitFieldInsn(Opcodes.GETFIELD, ZombieBuddyGameHooks.MOD, "require", "Ljava/util/ArrayList;");
            mv.visitInsn(Opcodes.ARETURN); mv.visitMaxs(1, 1); mv.visitEnd();
        }
        writer.visitEnd();
        byte[] transformed = new ZombieBuddyGameHooks(FJLLoggerImpl.bootstrap(false)).transform(null,
                ZombieBuddyGameHooks.MOD, null, null, writer.toByteArray());
        final int[] calls = {0};
        new ClassReader(transformed).accept(new ClassVisitor(Opcodes.ASM9) {
            @Override public MethodVisitor visitMethod(int a, String n, String d, String s, String[] e) {
                return new MethodVisitor(Opcodes.ASM9) {
                    @Override public void visitMethodInsn(int opcode, String owner, String name, String desc, boolean itf) {
                        if (name.equals("filterRequirements")) calls[0]++;
                    }
                };
            }
        }, 0);
        assertEquals(2, calls[0]);
    }

    @Test void namedLuaExposureSurvivesRepeatedFlushAndLuaReset() {
        zombie.Lua.LuaManager.env.clear();
        zombie.Lua.LuaManager.exposer = new zombie.Lua.LuaManager.FakeExposer();
        me.zed_0xff.zombie_buddy.Exposer.exposeClass(LuaApi.class, "Fixture.NamedApi");
        me.zed_0xff.zombie_buddy.Exposer.afterExposeAll();
        var table = (zombie.Lua.LuaManager.FakeTable) zombie.Lua.LuaManager.env.rawget("Fixture");
        Object named = table.rawget("NamedApi");
        assertNotNull(named);
        me.zed_0xff.zombie_buddy.Exposer.afterExposeAll();
        assertSame(named, table.rawget("NamedApi"));
        zombie.Lua.LuaManager.env.clear();
        zombie.Lua.LuaManager.exposer = new zombie.Lua.LuaManager.FakeExposer();
        me.zed_0xff.zombie_buddy.Exposer.afterExposeAll();
        table = (zombie.Lua.LuaManager.FakeTable) zombie.Lua.LuaManager.env.rawget("Fixture");
        assertNotNull(table.rawget("NamedApi"));
        assertNotSame(named, table.rawget("NamedApi"));
    }

    public static final class LuaApi { public static String value() { return "ok"; } }

    @Test void luaStatusUsesOwnerKeysActualInitializationAndSurvivesResetWithoutChangingJavaAbi() throws Exception {
        zombie.Lua.LuaManager.env.clear();
        zombie.Lua.LuaManager.exposer = new zombie.Lua.LuaManager.FakeExposer();
        Path root = temporary.resolve("status");
        writeFixture(root, false);
        DiscoveredPlugin plugin = ZombieBuddyDiscovery.discover(root, "test");
        ZombieBuddyRuntime runtime = runtime();
        runtime.installHooks(List.of(plugin));
        assertNull(me.zed_0xff.zombie_buddy.ZombieBuddy.getJavaModStatus("UnknownMod"));
        var pending = (zombie.Lua.LuaManager.FakeTable) me.zed_0xff.zombie_buddy.ZombieBuddy.getJavaModStatus("\\CommunityWorkshopMod");
        assertEquals(false, pending.rawget("loaded"));
        assertEquals(false, pending.rawget("persisted"));
        runtime.prepare(plugin);
        assertFalse(ZombieBuddyRuntime.getModStatuses().get("CommunityWorkshopMod").loaded());
        runtime.startMods(List.of("CommunityWorkshopMod"));
        assertEquals(List.of("CommunityWorkshopMod"), me.zed_0xff.zombie_buddy.ZombieBuddy.getActiveJavaMods());
        var active = (zombie.Lua.LuaManager.FakeTable) me.zed_0xff.zombie_buddy.ZombieBuddy.getActiveJavaModsTable();
        assertEquals(true, active.rawget("CommunityWorkshopMod"));
        var provider = (zombie.Lua.LuaManager.FakeTable) zombie.Lua.LuaManager.env.rawget("ZombieBuddy");
        assertEquals("getActiveJavaModsTable", ((java.lang.reflect.Method) provider.rawget("getActiveJavaMods")).getName());
        zombie.Lua.LuaManager.env.clear();
        zombie.Lua.LuaManager.exposer = new zombie.Lua.LuaManager.FakeExposer();
        me.zed_0xff.zombie_buddy.Exposer.afterExposeAll();
        provider = (zombie.Lua.LuaManager.FakeTable) zombie.Lua.LuaManager.env.rawget("ZombieBuddy");
        assertEquals("getActiveJavaModsTable", ((java.lang.reflect.Method) provider.rawget("getActiveJavaMods")).getName());
        runtime.refuse(plugin, "Regression refusal reason");
        var refused = (zombie.Lua.LuaManager.FakeTable) me.zed_0xff.zombie_buddy.ZombieBuddy.getJavaModStatus("CommunityWorkshopMod");
        assertEquals(false, refused.rawget("loaded"));
        assertEquals("Regression refusal reason", refused.rawget("reason"));
        assertNull(((zombie.Lua.LuaManager.FakeTable) me.zed_0xff.zombie_buddy.ZombieBuddy.getActiveJavaModsTable()).rawget("CommunityWorkshopMod"));
        assertTrue(me.zed_0xff.zombie_buddy.ZombieBuddy.getActiveJavaMods().isEmpty());
    }

    @Test void suppressesOnlySubscribedFrameworkLuaByActualModId() throws Exception {
        Path framework = temporary.resolve("unexpected-folder/42");
        Path other = temporary.resolve("ZombieBuddy-looking-name/42");
        Files.createDirectories(framework); Files.createDirectories(other);
        Files.writeString(framework.resolve("mod.info"), "id=ZombieBuddy\n");
        Files.writeString(other.resolve("mod.info"), "id=OtherJavaMod\nrequire=\\ZombieBuddy\n");
        assertTrue(ZombieBuddyRuntime.belongsToFramework(framework.resolve("media/lua/client/Options.lua").toString()));
        assertFalse(ZombieBuddyRuntime.belongsToFramework(other.resolve("media/lua/client/ZombieBuddy.lua").toString()));
    }

    @Test void selectsNewestCompatibleBuildDirectoryAndRejectsFutureBuild() throws Exception {
        Path root = temporary.resolve("versioned");
        for (String directory : List.of("42", "42.13", "42.20", "42.21", "43")) Files.createDirectories(root.resolve(directory));
        assertEquals(root.resolve("42.20"), ZombieBuddyDiscovery.selectVersionDirectory(root, "42.20.4"));
        assertEquals(root.resolve("42.13"), ZombieBuddyDiscovery.selectVersionDirectory(root, "42.19.0"));
    }

    public static final class Mod {
        private final String id;
        Mod(String id) { this.id = id; }
        public String getId() { return id; }
    }

    private ZombieBuddyRuntime runtime() {
        return new ZombieBuddyRuntime(instrumentation(new Class<?>[0], true, (type, bytes) -> bytes),
                FJLLoggerImpl.bootstrap(false), temporary.resolve("loader"));
    }

    private Instrumentation instrumentation(Class<?>[] loaded, boolean modifiable,
                                            java.util.function.BiFunction<Class<?>, byte[], byte[]> retransform) {
        return (Instrumentation) Proxy.newProxyInstance(getClass().getClassLoader(),
                new Class<?>[]{Instrumentation.class}, (proxy, method, args) -> {
                    if (method.getName().equals("getAllLoadedClasses")) return loaded;
                    if (method.getName().equals("isModifiableClass")) return modifiable;
                    if (method.getName().equals("retransformClasses")) {
                        for (Class<?> type : (Class<?>[]) args[0]) retransform.apply(type, resource(type.getName()));
                        return null;
                    }
                    if (method.getName().equals("appendToSystemClassLoaderSearch")) {
                        ((java.util.jar.JarFile) args[0]).close();
                        return null;
                    }
                    if (method.getReturnType() == boolean.class) return true;
                    return null;
                });
    }

    private void writeFixture(Path root, boolean legacy) throws Exception {
        Files.createDirectories(root.resolve("42"));
        Files.writeString(root.resolve("42/mod.info"), "id=CommunityWorkshopMod\nrequire=\\ZombieBuddy\n"
                + "javaJarFile=media/java/Community.jar\njavaPkgName=examples.zb\nZBVersionMin=2.0.0\n");
        Path jar = root.resolve("common/media/java/Community.jar");
        Files.createDirectories(jar.getParent());
        try (JarOutputStream output = new JarOutputStream(Files.newOutputStream(jar))) {
            for (String suffix : List.of("", "$Value", "$Skip", "$Strict", "$Bindings")) {
                String name = "examples.zb.CommunityMod" + suffix;
                byte[] bytes = resource(name);
                if (legacy) {
                    ClassWriter writer = new ClassWriter(0);
                    new ClassReader(bytes).accept(new ClassRemapper(writer, new Remapper() {
                        @Override public String map(String type) { return type.replace("zombie_buddy/annotations/Patch", "zombie_buddy/Patch"); }
                    }), 0);
                    bytes = writer.toByteArray();
                }
                output.putNextEntry(new JarEntry(name.replace('.', '/') + ".class"));
                output.write(bytes); output.closeEntry();
            }
        }
    }

    private static byte[] resource(String name) throws IOException {
        try (var input = ZombieBuddyCompatibilityTest.class.getClassLoader().getResourceAsStream(name.replace('.', '/') + ".class")) {
            assertNotNull(input, name);
            return input.readAllBytes();
        }
    }
}
