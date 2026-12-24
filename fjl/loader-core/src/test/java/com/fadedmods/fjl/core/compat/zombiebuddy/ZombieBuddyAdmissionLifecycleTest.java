package com.fadedmods.fjl.core.compat.zombiebuddy;

import com.fadedmods.fjl.core.discovery.DiscoveredPlugin;
import com.fadedmods.fjl.api.FJLEnvironment;
import com.fadedmods.fjl.core.enabled.EnabledModResolver;
import com.fadedmods.fjl.core.enabled.PluginSelectionSession;
import com.fadedmods.fjl.core.log.FJLLoggerImpl;
import net.bytebuddy.dynamic.loading.ByteArrayClassLoader;
import org.junit.jupiter.api.Test;
import org.junit.jupiter.api.io.TempDir;
import org.objectweb.asm.*;

import java.lang.instrument.Instrumentation;
import java.lang.reflect.Proxy;
import java.nio.file.Files;
import java.nio.file.Path;
import java.util.*;
import java.util.jar.JarEntry;
import java.util.jar.JarOutputStream;

import static org.junit.jupiter.api.Assertions.*;

class ZombieBuddyAdmissionLifecycleTest {
    private static final String TARGET = "admissionfixture.zzzprovider.Target";
    private static final String PATCH = "Lme/zed_0xff/zombie_buddy/Patch";
    @TempDir Path temporary;
    private int runtimeSequence;

    @Test void reversedDiscoveryProducesIdenticalDependencyAndExecutablePatchOrder() throws Exception {
        var provider = plugin("Provider", "admissionfixture.zzzprovider", "", Map.of(TARGET, target()));
        var first = plugin("First", "admissionfixture.zzfirst", "", Map.of(
                "admissionfixture.zzfirst.Advice", advice("admissionfixture.zzfirst.Advice", ":first")));
        // This ID sorts first: loadAfter must determine order instead of discovery or alphabetical order.
        var second = plugin("Second", "admissionfixture.aasecond", "loadAfter=\\First\n", Map.of(
                "admissionfixture.aasecond.Advice", advice("admissionfixture.aasecond.Advice", ":second")));
        List<DiscoveredPlugin> forward = List.of(second, first, provider);
        List<DiscoveredPlugin> reverse = List.of(provider, first, second);
        List<String> expected = List.of(provider.getId(), first.getId(), second.getId());
        for (List<DiscoveredPlugin> input : List.of(forward, reverse)) {
            ZombieBuddyAdmission plan = ZombieBuddyAdmission.inspect(input, input, getClass().getClassLoader());
            assertTrue(plan.refusals.isEmpty(), plan.refusals.toString());
            assertEquals(expected, plan.order.stream().map(DiscoveredPlugin::getId).toList());
            assertEquals(Set.of(provider.getId()), plan.dependencies.get(first.getId()));
            assertEquals(Set.of(provider.getId()), plan.dependencies.get(second.getId()),
                    "loadAfter orders an optional integration without converting it into a required dependency");
        }
        String result = executePatchedTarget(forward);
        assertEquals(result, executePatchedTarget(reverse));
        assertTrue(result.startsWith("base"), result);
        assertTrue(result.contains(":first") && result.contains(":second"), result);
        assertEquals("base".length() + ":first".length() + ":second".length(), result.length(),
                "Both selected patches must execute exactly once");
    }

    @Test void failedPreloadRevokesTransitiveDependentsButPreservesUnrelatedEligibility() throws Exception {
        List<DiscoveredPlugin> selected = lifecyclePlugins(true);
        ZombieBuddyRuntime runtime = preparedRuntime(selected);
        selected.forEach(p -> assertRequirementsSatisfied(p, true));

        // The fake instrumentation deliberately does not append JARs. Its missing PreMain is
        // a real entrypoint linkage failure, without loading fixture code into the test JVM.
        Map<String, Throwable> failed = runtime.startPreloads();
        DiscoveredPlugin base = owner(selected, "Base");
        assertEquals(Set.of(base.getId(), owner(selected, "Dependent").getId(), owner(selected, "Leaf").getId()), failed.keySet());
        assertInstanceOf(ClassNotFoundException.class, failed.get(base.getId()));
        for (String owner : List.of("Dependent", "Leaf")) {
            Throwable reason = failed.get(owner(selected, owner).getId());
            assertSame(failed.get(base.getId()), reason.getCause());
            assertTrue(reason.getMessage().contains(base.getId()));
        }
        assertFailureEligibility(selected);
        assertTrue(runtime.startPreloads().isEmpty(), "Failed entrypoints must never execute again in this JVM");
        assertDoesNotThrow(() -> runtime.startMods(List.of("Leaf")), "Recorded failures must still allow menu recovery");
        assertTrue(ZombieBuddyRuntime.getActiveModIds().isEmpty());
    }

    @Test void failedMainRevokesDependentsAcrossRevalidationAndLaterActivation() throws Exception {
        List<DiscoveredPlugin> selected = lifecyclePlugins(false);
        ZombieBuddyRuntime runtime = preparedRuntime(selected);
        IllegalStateException failure = assertThrows(IllegalStateException.class,
                () -> runtime.startMods(List.of("Base")));
        assertInstanceOf(ClassNotFoundException.class, failure.getCause());
        assertFailureEligibility(selected);

        runtime.validateSelected(selected.reversed());
        assertFailureEligibility(selected);
        assertDoesNotThrow(() -> runtime.startMods(List.of("Dependent", "Leaf")),
                "Recorded failures must still allow menu recovery");
        assertFailureEligibility(selected);
        assertTrue(ZombieBuddyRuntime.getActiveModIds().isEmpty());
    }

    @Test void clientStartupFailureAllowsMenuButCannotEnterAnyWorldAfterDisablingTheMod() throws Exception {
        PluginSelectionSession session = session(FJLEnvironment.CLIENT);
        List<DiscoveredPlugin> selected = lifecyclePlugins(false);
        ZombieBuddyRuntime runtime = preparedRuntime(selected, session);
        assertDoesNotThrow(() -> runtime.loadModsForGame(List.of("Base")));
        assertFailureEligibility(selected);
        for (String target : List.of("menu", "newGame", "save|Sandbox|test", "server|localhost:16261")) {
            var check = session.beginWorldLoading("", target);
            assertFalse(check.compatible(), "Disabling the failed mod cannot undo partial Java state");
            assertTrue(check.restartPossible());
            assertTrue(check.message().contains("fully restart"));
        }
    }

    @Test void serversUnconfiguredClientsAndClientsAfterWorldEntryRetainStartupFailure() throws Exception {
        for (String context : List.of("server", "unconfigured", "after-world")) {
            PluginSelectionSession session = context.equals("unconfigured") ? new PluginSelectionSession()
                    : session(context.equals("server") ? FJLEnvironment.SERVER : FJLEnvironment.CLIENT);
            if (context.equals("after-world")) assertTrue(session.beginWorldLoading("", "menu").compatible());
            ZombieBuddyRuntime runtime = preparedRuntime(lifecyclePlugins(false), session);
            assertThrows(IllegalStateException.class, () -> runtime.loadModsForGame(List.of("Base")), context);
        }
    }

    @Test void preloadFailureBeforeSelectionConfigurationStillRequiresFreshJvm() throws Exception {
        PluginSelectionSession session = new PluginSelectionSession();
        ZombieBuddyRuntime runtime = preparedRuntime(lifecyclePlugins(true), session);
        assertFalse(runtime.startPreloads().isEmpty());
        configureSession(session, FJLEnvironment.CLIENT);
        assertFalse(session.check("", "menu").compatible());
        // Rebinding a selection/bridge in the same process cannot clear the failure.
        configureSession(session, FJLEnvironment.CLIENT);
        assertFalse(session.beginWorldLoading("", "newGame").compatible());
    }

    private PluginSelectionSession session(FJLEnvironment environment) {
        PluginSelectionSession session = new PluginSelectionSession();
        configureSession(session, environment);
        return session;
    }

    private void configureSession(PluginSelectionSession session, FJLEnvironment environment) {
        EnabledModResolver resolver = new EnabledModResolver(FJLLoggerImpl.bootstrap(false), temporary.resolve("profiles"),
                temporary, "default", "", environment);
        session.configure(resolver, List::of, List.of(), temporary, environment);
    }

    private List<DiscoveredPlugin> lifecyclePlugins(boolean preload) throws Exception {
        String pkg = "admissionfixture.failure.base";
        var base = plugin("Base", pkg, preload ? "javaPreload=true\n" : "",
                preload ? Map.of(pkg + ".PreMain", entrypoint(pkg + ".PreMain", "premain")) : Map.of());
        var dependent = plugin("Dependent", "admissionfixture.failure.dependent", "require=\\Base\n", Map.of());
        var leaf = plugin("Leaf", "admissionfixture.failure.leaf", "require=\\Dependent\n", Map.of());
        var unrelated = plugin("Unrelated", "admissionfixture.failure.unrelated", "", Map.of());
        return List.of(leaf, unrelated, dependent, base);
    }

    private ZombieBuddyRuntime preparedRuntime(List<DiscoveredPlugin> selected) throws Exception {
        return preparedRuntime(selected, new PluginSelectionSession());
    }

    private ZombieBuddyRuntime preparedRuntime(List<DiscoveredPlugin> selected, PluginSelectionSession session) throws Exception {
        ZombieBuddyRuntime runtime = runtime(session);
        runtime.installHooks(selected);
        assertTrue(runtime.prepareSelected(selected).isEmpty());
        return runtime;
    }

    private void assertFailureEligibility(List<DiscoveredPlugin> selected) {
        for (DiscoveredPlugin plugin : selected)
            assertRequirementsSatisfied(plugin, plugin.getZombieBuddyMetadata().modId().equals("Unrelated"));
    }

    public record ModInfo(String id) { public String getId() { return id; } }

    private static void assertRequirementsSatisfied(DiscoveredPlugin plugin, boolean satisfied) {
        var required = new ArrayList<>(List.of("\\ZombieBuddy", "LuaDependency"));
        assertEquals(satisfied ? List.of("LuaDependency") : required,
                ZombieBuddyRuntime.filterRequirements(new ModInfo(plugin.getZombieBuddyMetadata().modId()), required),
                plugin.getZombieBuddyMetadata().modId());
        assertEquals(List.of("\\ZombieBuddy", "LuaDependency"), required, "PZ's original dependency list is preserved");
    }

    private static DiscoveredPlugin owner(List<DiscoveredPlugin> selected, String owner) {
        return selected.stream().filter(p -> p.getZombieBuddyMetadata().modId().equals(owner)).findFirst().orElseThrow();
    }

    private String executePatchedTarget(List<DiscoveredPlugin> selected) throws Exception {
        ZombieBuddyRuntime runtime = runtime();
        assertTrue(runtime.prepareSelected(selected).isEmpty());
        byte[] patched = runtime.transform(ClassLoader.getSystemClassLoader(), TARGET.replace('.', '/'), null, null, target());
        assertNotNull(patched);
        ClassLoader isolated = new ByteArrayClassLoader.ChildFirst(getClass().getClassLoader(), Map.of(TARGET, patched),
                ByteArrayClassLoader.PersistenceHandler.MANIFEST);
        return (String) isolated.loadClass(TARGET).getMethod("value").invoke(null);
    }

    private ZombieBuddyRuntime runtime() {
        return runtime(new PluginSelectionSession());
    }

    private ZombieBuddyRuntime runtime(PluginSelectionSession session) {
        Instrumentation instrumentation = (Instrumentation) Proxy.newProxyInstance(getClass().getClassLoader(),
                new Class<?>[]{Instrumentation.class}, (proxy, method, args) -> {
                    if (method.getName().equals("getAllLoadedClasses")) return new Class<?>[0];
                    if (method.getName().equals("appendToSystemClassLoaderSearch")) {
                        ((java.util.jar.JarFile) args[0]).close();
                        return null;
                    }
                    if (method.getReturnType() == boolean.class) return true;
                    return null;
                });
        return new ZombieBuddyRuntime(instrumentation, FJLLoggerImpl.bootstrap(false), temporary.resolve("loader-" + runtimeSequence++), session);
    }

    private DiscoveredPlugin plugin(String owner, String pkg, String metadata, Map<String, byte[]> extraClasses) throws Exception {
        Path root = temporary.resolve(owner), version = root.resolve("42");
        Files.createDirectories(version);
        Files.writeString(version.resolve("mod.info"), "id=" + owner + "\njavaPkgName=" + pkg + "\njavaJarFile=fixture.jar\n" + metadata);
        Map<String, byte[]> classes = new LinkedHashMap<>(extraClasses);
        classes.put(pkg + ".Main", entrypoint(pkg + ".Main", "main"));
        try (JarOutputStream output = new JarOutputStream(Files.newOutputStream(version.resolve("fixture.jar")))) {
            for (var entry : classes.entrySet()) {
                output.putNextEntry(new JarEntry(entry.getKey().replace('.', '/') + ".class"));
                output.write(entry.getValue()); output.closeEntry();
            }
        }
        return ZombieBuddyDiscovery.discover(root, "admission-lifecycle-test", "42.21.0");
    }

    private static byte[] entrypoint(String name, String methodName) {
        ClassWriter writer = new ClassWriter(0);
        writer.visit(Opcodes.V17, Opcodes.ACC_PUBLIC, name.replace('.', '/'), null, "java/lang/Object", null);
        MethodVisitor method = writer.visitMethod(Opcodes.ACC_PUBLIC | Opcodes.ACC_STATIC, methodName, "([Ljava/lang/String;)V", null, null);
        method.visitCode(); method.visitInsn(Opcodes.RETURN); method.visitMaxs(0, 1); method.visitEnd();
        writer.visitEnd(); return writer.toByteArray();
    }

    private static byte[] target() {
        ClassWriter writer = new ClassWriter(0);
        writer.visit(Opcodes.V17, Opcodes.ACC_PUBLIC, TARGET.replace('.', '/'), null, "java/lang/Object", null);
        MethodVisitor method = writer.visitMethod(Opcodes.ACC_PUBLIC | Opcodes.ACC_STATIC, "value", "()Ljava/lang/String;", null, null);
        method.visitCode(); method.visitLdcInsn("base"); method.visitInsn(Opcodes.ARETURN);
        method.visitMaxs(1, 0); method.visitEnd(); writer.visitEnd(); return writer.toByteArray();
    }

    private static byte[] advice(String name, String suffix) {
        ClassWriter writer = new ClassWriter(0);
        writer.visit(Opcodes.V17, Opcodes.ACC_PUBLIC, name.replace('.', '/'), null, "java/lang/Object", null);
        AnnotationVisitor patch = writer.visitAnnotation(PATCH + ";", true);
        patch.visit("className", TARGET); patch.visit("methodName", "value"); patch.visitEnd();
        MethodVisitor method = writer.visitMethod(Opcodes.ACC_PUBLIC | Opcodes.ACC_STATIC, "exit", "(Ljava/lang/String;)V", null, null);
        method.visitAnnotation(PATCH + "$OnExit;", true).visitEnd();
        AnnotationVisitor value = method.visitParameterAnnotation(0, PATCH + "$Return;", true);
        value.visit("readOnly", false); value.visitEnd();
        method.visitCode(); method.visitVarInsn(Opcodes.ALOAD, 0); method.visitLdcInsn(suffix);
        method.visitMethodInsn(Opcodes.INVOKEVIRTUAL, "java/lang/String", "concat", "(Ljava/lang/String;)Ljava/lang/String;", false);
        method.visitVarInsn(Opcodes.ASTORE, 0); method.visitInsn(Opcodes.RETURN);
        method.visitMaxs(2, 1); method.visitEnd(); writer.visitEnd(); return writer.toByteArray();
    }
}
