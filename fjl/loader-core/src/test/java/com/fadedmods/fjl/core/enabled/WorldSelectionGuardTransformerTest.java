package com.fadedmods.fjl.core.enabled;

import com.fadedmods.fjl.api.*;
import com.fadedmods.fjl.core.discovery.DiscoveredPlugin;
import com.fadedmods.fjl.core.log.FJLLoggerImpl;
import com.fadedmods.fjl.core.plugin.PluginContainerImpl;
import org.junit.jupiter.api.BeforeEach;
import org.junit.jupiter.api.Test;
import org.junit.jupiter.api.io.TempDir;
import org.objectweb.asm.ClassWriter;
import org.objectweb.asm.MethodVisitor;
import org.objectweb.asm.Opcodes;
import zombie.Lua.LuaManager;
import zombie.ZomboidFileSystem;
import zombie.network.GameClient;
import zombie.savefile.SavefileNaming;

import java.lang.reflect.InvocationTargetException;
import java.lang.reflect.Method;
import java.nio.file.Path;
import java.util.List;
import java.util.Map;

import static org.junit.jupiter.api.Assertions.*;

class WorldSelectionGuardTransformerTest {
    @TempDir Path home;
    private final FJLLoggerImpl logger = FJLLoggerImpl.bootstrap(false);

    @BeforeEach
    void reset() {
        GameClient.client = false;
        ZomboidFileSystem.instance.mods.clear();
        LuaManager.worldReads = 0;
        SavefileNaming.worldWrites = 0;
    }

    @Test
    void directWorldCreationAndLoadAreBlockedBeforeOriginalCode() throws Exception {
        configureSession(true);
        for (boolean create : List.of(true, false)) {
            Method method = fixture(create);
            InvocationTargetException failure = assertThrows(InvocationTargetException.class,
                    () -> invoke(method, create));
            assertInstanceOf(IllegalStateException.class, failure.getCause());
            assertTrue(failure.getCause().getMessage().contains("FJL blocked world"));
        }
        assertEquals(0, LuaManager.worldReads);
        assertEquals(0, SavefileNaming.worldWrites);
    }

    @Test
    void matchingJavaAllowsBothWorldOperationsWithoutDependingOnLuaUi() throws Exception {
        configureSession(false);
        invoke(fixture(true), true);
        invoke(fixture(false), false);
        assertEquals(1, SavefileNaming.worldWrites);
        assertEquals(1, LuaManager.worldReads);
    }

    private void configureSession(boolean mismatch) {
        EnabledModResolver resolver = new EnabledModResolver(logger, home.resolve("profiles"), home,
                "default", "", FJLEnvironment.CLIENT);
        PluginManifest manifest = new PluginManifest(1, "test.stale", "Stale Java", FJLVersion.parse("1.0.0"),
                "", List.of(), PluginEnvironment.BOTH, FJLVersion.parse("0.1.0"), List.of("42.20.*"),
                Map.of("common", List.of("test.Entry")), Map.of(), Map.of(), Map.of(), List.of(), false, true);
        PluginContainerImpl container = new PluginContainerImpl(new DiscoveredPlugin(
                home.resolve("stale.jar"), manifest, "sha", "test", false));
        container.setState(PluginState.LOADED);
        PluginSelectionSession.INSTANCE.configure(resolver, List::of, mismatch ? List.of(container) : List.of(),
                home, FJLEnvironment.CLIENT);
    }

    private Method fixture(boolean create) throws Exception {
        String owner = create ? WorldSelectionGuardTransformer.CREATE_TARGET : WorldSelectionGuardTransformer.LOAD_TARGET;
        ClassWriter writer = new ClassWriter(ClassWriter.COMPUTE_FRAMES | ClassWriter.COMPUTE_MAXS);
        writer.visit(Opcodes.V25, Opcodes.ACC_PUBLIC, owner, null, "java/lang/Object", null);
        MethodVisitor init = writer.visitMethod(Opcodes.ACC_PUBLIC, "<init>", "()V", null, null);
        init.visitCode();
        init.visitVarInsn(Opcodes.ALOAD, 0);
        init.visitMethodInsn(Opcodes.INVOKESPECIAL, "java/lang/Object", "<init>", "()V", false);
        init.visitInsn(Opcodes.RETURN);
        init.visitMaxs(0, 0);
        init.visitEnd();
        MethodVisitor entry = writer.visitMethod(Opcodes.ACC_PUBLIC | (create ? Opcodes.ACC_STATIC : 0),
                create ? "createWorld" : "enter", create ? "(Ljava/lang/String;)V" : "()V", null, null);
        entry.visitCode();
        entry.visitLdcInsn("fixture");
        entry.visitMethodInsn(Opcodes.INVOKESTATIC,
                create ? "zombie/savefile/SavefileNaming" : "zombie/Lua/LuaManager",
                create ? "ensureSubdirectoriesExist" : "LoadDirBase", "(Ljava/lang/String;)V", false);
        entry.visitInsn(Opcodes.RETURN);
        entry.visitMaxs(0, 0);
        entry.visitEnd();
        writer.visitEnd();
        byte[] bytes = new WorldSelectionGuardTransformer(logger).apply(writer.toByteArray());
        Class<?> type = new ClassLoader(getClass().getClassLoader()) {
            Class<?> define() { return defineClass(owner.replace('/', '.'), bytes, 0, bytes.length); }
        }.define();
        return create ? type.getMethod("createWorld", String.class) : type.getMethod("enter");
    }

    private static void invoke(Method method, boolean create) throws Exception {
        if (create) method.invoke(null, "fixture");
        else method.invoke(method.getDeclaringClass().getConstructor().newInstance());
    }
}
