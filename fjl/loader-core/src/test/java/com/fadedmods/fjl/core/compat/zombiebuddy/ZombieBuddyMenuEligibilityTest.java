package com.fadedmods.fjl.core.compat.zombiebuddy;

import com.fadedmods.fjl.core.discovery.DiscoveredPlugin;
import com.fadedmods.fjl.core.enabled.PluginSelectionSession;
import com.fadedmods.fjl.core.log.FJLLoggerImpl;
import org.junit.jupiter.api.Test;
import org.junit.jupiter.api.io.TempDir;
import org.objectweb.asm.ClassWriter;
import org.objectweb.asm.MethodVisitor;
import org.objectweb.asm.Opcodes;

import java.io.IOException;
import java.lang.instrument.Instrumentation;
import java.lang.reflect.Proxy;
import java.nio.file.Files;
import java.nio.file.Path;
import java.util.LinkedHashMap;
import java.util.ArrayList;
import java.util.List;
import java.util.Map;
import java.util.Set;
import java.util.concurrent.atomic.AtomicInteger;
import java.util.jar.JarEntry;
import java.util.jar.JarOutputStream;

import static org.junit.jupiter.api.Assertions.*;

class ZombieBuddyMenuEligibilityTest {
    private static final String INITIALIZED = "fjl.menu.fixture.initialized";
    @TempDir Path temporary;

    @Test void unselectedPreviewReadsBytecodeWithoutLoadingOrInitializingModClasses() throws Exception {
        var candidate = plugin("NewSubscription", "menufixture.subscription", "require=\\zOmBiEbUdDy\n", Map.of());
        AtomicInteger classLoads = new AtomicInteger();
        ClassLoader resources = new ClassLoader(getClass().getClassLoader()) {
            @Override protected Class<?> loadClass(String name, boolean resolve) throws ClassNotFoundException {
                if (name.startsWith("menufixture.")) classLoads.incrementAndGet();
                return super.loadClass(name, resolve);
            }
        };
        System.clearProperty(INITIALIZED);
        try {
            var eligibility = new ZombieBuddyMenuEligibility(List.of(candidate), resources);
            assertEquals(Set.of("NewSubscription"), eligibility.eligibleModIds(Set.of()));
            assertEquals(0, classLoads.get(), "A Mods-screen preview must never define a mod class");
            assertNull(System.getProperty(INITIALIZED));
        } finally { System.clearProperty(INITIALIZED); }
    }

    @Test void inactiveAlternativesAreInspectedSeparatelyRatherThanAsOnePatchNamespace() throws Exception {
        String helper = "menufixture.shared.Helper";
        var first = plugin("RendererA", "menufixture.renderer.a", "", Map.of(helper, marker(helper, 1)));
        var second = plugin("RendererB", "menufixture.renderer.b", "", Map.of(helper, marker(helper, 2)));
        List<DiscoveredPlugin> known = List.of(first, second);
        assertFalse(ZombieBuddyAdmission.inspect(known, known, getClass().getClassLoader()).refusals.isEmpty(),
                "These alternatives really do conflict if selected together");
        assertEquals(Set.of("RendererA", "RendererB"), eligibility(known).eligibleModIds(Set.of()),
                "Subscribing to an alternative must not make a supported renderer impossible to select");
    }

    @Test void explicitDependencyClosureIsPreviewedAndDynamicRefusalsRevokeItsDependents() throws Exception {
        var base = plugin("Base", "menufixture.base", "", Map.of());
        var dependent = plugin("Dependent", "menufixture.dependent", "require=\\ZombieBuddy,\\Base\n", Map.of());
        var leaf = plugin("Leaf", "menufixture.leaf", "require=\\Dependent\n", Map.of());
        var unrelated = plugin("Unrelated", "menufixture.unrelated", "", Map.of());
        var eligibility = eligibility(List.of(leaf, unrelated, dependent, base));
        assertEquals(Set.of("Base", "Dependent", "Leaf", "Unrelated"), eligibility.eligibleModIds(Set.of()));
        assertEquals(Set.of("Unrelated"), eligibility.eligibleModIds(Set.of(base.getId())),
                "A later startup, preparation, policy or version refusal stays authoritative");
        assertEquals(Set.of("Base", "Unrelated"), eligibility.eligibleModIds(Set.of(dependent.getId())));
    }

    @Test void ambiguousJavaOwnerCannotBeGuessedForCandidateOrDependency() throws Exception {
        var first = plugin("SharedOwner", "menufixture.shared.a", "", Map.of());
        var second = plugin("SharedOwner", "menufixture.shared.b", "", Map.of());
        var dependent = plugin("Dependent", "menufixture.needs.shared", "require=\\SharedOwner\n", Map.of());
        assertTrue(eligibility(List.of(first, second, dependent)).eligibleModIds(Set.of()).isEmpty());
    }

    @Test void brokenJarAndChangedJarAreNeverAdvertisedAsSupported() throws Exception {
        var broken = plugin("Broken", "menufixture.broken", "", Map.of("menufixture.broken.Bad", new byte[]{0}));
        var changed = plugin("Changed", "menufixture.changed", "", Map.of());
        var healthy = plugin("Healthy", "menufixture.healthy", "", Map.of());
        var eligibility = eligibility(List.of(broken, changed, healthy));
        assertEquals(Set.of("Changed", "Healthy"), eligibility.eligibleModIds(Set.of()));
        Files.writeString(changed.getJarPath(), "Workshop replaced this archive");
        assertEquals(Set.of("Healthy"), eligibility.eligibleModIds(Set.of()),
                "Cached bytecode admission must not conceal replacement after discovery");
    }

    @Test void requiredJavaCycleAndUnknownLuaCompanionsRemainIneligible() throws Exception {
        var first = plugin("First", "menufixture.cycle.first", "require=\\Second\n", Map.of());
        var second = plugin("Second", "menufixture.cycle.second", "require=\\First\n", Map.of());
        var healthy = plugin("Healthy", "menufixture.cycle.healthy", "", Map.of());
        Set<String> eligible = eligibility(List.of(first, second, healthy)).eligibleModIds(Set.of());
        assertEquals(Set.of("Healthy"), eligible);
        assertFalse(eligible.contains("UnknownLuaCompanion"),
                "No Java declaration is not evidence that a Lua companion's upstream services are supported");
    }

    @Test void runtimeMenuPreviewDoesNotPublishUnselectedAlternativeOrChangeSelectedAdmission() throws Exception {
        String helper = "menufixture.runtime.Helper";
        var first = plugin("RendererA", "menufixture.runtime.a", "", Map.of(helper, marker(helper, 1)));
        var second = plugin("RendererB", "menufixture.runtime.b", "", Map.of(helper, marker(helper, 2)));
        List<String> published = new ArrayList<>();
        ZombieBuddyRuntime runtime = runtime(published);
        published.clear(); // Provider API publication, when embedded, is independent of mod preparation.
        runtime.installHooks(List.of(first, second));
        runtime.configureMenuEligibility(Set.of(first.getId(), second.getId()));
        var required = new ArrayList<>(List.of("\\zOmBiEbUdDy", "OtherRequirement"));
        assertEquals(List.of("OtherRequirement"), ZombieBuddyRuntime.filterRequirements(new Mod("RendererB"), required));
        assertTrue(published.isEmpty(), "A menu preview must not append any mod JAR");

        assertTrue(runtime.prepareSelected(List.of(first)).isEmpty(),
                "The unselected conflicting renderer must not enter selected-set admission");
        assertEquals(List.of(first.getJarPath().toString()), published);
        assertEquals(List.of("OtherRequirement"), ZombieBuddyRuntime.filterRequirements(new Mod("RendererB"), required));
        assertTrue(ZombieBuddyRuntime.getModStatuses().get("RendererB").reason().startsWith("Not active in this JVM"));
        assertSame(required, ZombieBuddyRuntime.filterRequirements(new Mod("UnknownLuaCompanion"), required));
        assertEquals(List.of("\\zOmBiEbUdDy", "OtherRequirement"), required,
                "The original game metadata is never rewritten");
    }

    @Test void runtimeRefusalsAndPolicyBlocksCannotBeUndoneByMenuPreviewOrRevalidation() throws Exception {
        var base = plugin("Base", "menufixture.runtime.base", "", Map.of());
        var dependent = plugin("Dependent", "menufixture.runtime.dependent", "require=\\Base\n", Map.of());
        var disabled = plugin("Disabled", "menufixture.runtime.disabled", "", Map.of());
        ZombieBuddyRuntime runtime = runtime(new ArrayList<>());
        runtime.installHooks(List.of(base, dependent, disabled));
        runtime.configureMenuEligibility(Set.of(base.getId(), dependent.getId()));
        var required = new ArrayList<>(List.of("\\ZombieBuddy"));
        assertEquals(List.of(), ZombieBuddyRuntime.filterRequirements(new Mod("Dependent"), required));
        assertSame(required, ZombieBuddyRuntime.filterRequirements(new Mod("Disabled"), required));
        runtime.refuse(base, "Recorded preparation refusal");
        runtime.validateSelected(List.of());
        assertSame(required, ZombieBuddyRuntime.filterRequirements(new Mod("Base"), required));
        assertSame(required, ZombieBuddyRuntime.filterRequirements(new Mod("Dependent"), required),
                "Previewed dependents must retain the provider requirement after the Java owner fails");
    }

    public record Mod(String id) { public String getId() { return id; } }

    private ZombieBuddyRuntime runtime(List<String> published) {
        Instrumentation instrumentation = (Instrumentation) Proxy.newProxyInstance(getClass().getClassLoader(),
                new Class<?>[]{Instrumentation.class}, (proxy, method, arguments) -> {
                    if (method.getName().equals("getAllLoadedClasses")) return new Class<?>[0];
                    if (method.getName().equals("appendToSystemClassLoaderSearch")) {
                        java.util.jar.JarFile archive = (java.util.jar.JarFile) arguments[0];
                        published.add(archive.getName());
                        archive.close();
                        return null;
                    }
                    if (method.getReturnType() == boolean.class) return true;
                    return null;
                });
        return new ZombieBuddyRuntime(instrumentation, FJLLoggerImpl.bootstrap(false), temporary.resolve("loader"),
                new PluginSelectionSession());
    }

    private ZombieBuddyMenuEligibility eligibility(List<DiscoveredPlugin> known) {
        return new ZombieBuddyMenuEligibility(known, getClass().getClassLoader());
    }

    private DiscoveredPlugin plugin(String owner, String pkg, String metadata,
                                    Map<String, byte[]> extraClasses) throws IOException {
        Path root = temporary.resolve(pkg), version = root.resolve("42");
        Files.createDirectories(version);
        Files.writeString(version.resolve("mod.info"), "id=" + owner + "\njavaPkgName=" + pkg
                + "\njavaJarFile=fixture.jar\n" + metadata);
        Map<String, byte[]> classes = new LinkedHashMap<>(extraClasses);
        classes.put(pkg + ".Main", main(pkg + ".Main"));
        try (JarOutputStream output = new JarOutputStream(Files.newOutputStream(version.resolve("fixture.jar")))) {
            for (var entry : classes.entrySet()) {
                output.putNextEntry(new JarEntry(entry.getKey().replace('.', '/') + ".class"));
                output.write(entry.getValue());
                output.closeEntry();
            }
        }
        return ZombieBuddyDiscovery.discover(root, "menu-eligibility-test", "42.21.0");
    }

    private static byte[] main(String name) {
        ClassWriter writer = new ClassWriter(0);
        writer.visit(Opcodes.V17, Opcodes.ACC_PUBLIC, name.replace('.', '/'), null, "java/lang/Object", null);
        MethodVisitor initializer = writer.visitMethod(Opcodes.ACC_STATIC, "<clinit>", "()V", null, null);
        initializer.visitCode();
        initializer.visitLdcInsn(INITIALIZED);
        initializer.visitLdcInsn("true");
        initializer.visitMethodInsn(Opcodes.INVOKESTATIC, "java/lang/System", "setProperty",
                "(Ljava/lang/String;Ljava/lang/String;)Ljava/lang/String;", false);
        initializer.visitInsn(Opcodes.POP);
        initializer.visitInsn(Opcodes.RETURN);
        initializer.visitMaxs(2, 0);
        initializer.visitEnd();
        MethodVisitor method = writer.visitMethod(Opcodes.ACC_PUBLIC | Opcodes.ACC_STATIC, "main",
                "([Ljava/lang/String;)V", null, null);
        method.visitCode();
        method.visitInsn(Opcodes.RETURN);
        method.visitMaxs(0, 1);
        method.visitEnd();
        writer.visitEnd();
        return writer.toByteArray();
    }

    private static byte[] marker(String name, int value) {
        ClassWriter writer = new ClassWriter(0);
        writer.visit(Opcodes.V17, Opcodes.ACC_PUBLIC, name.replace('.', '/'), null, "java/lang/Object", null);
        MethodVisitor method = writer.visitMethod(Opcodes.ACC_PUBLIC | Opcodes.ACC_STATIC, "value", "()I", null, null);
        method.visitCode();
        method.visitLdcInsn(value);
        method.visitInsn(Opcodes.IRETURN);
        method.visitMaxs(1, 0);
        method.visitEnd();
        writer.visitEnd();
        return writer.toByteArray();
    }
}
