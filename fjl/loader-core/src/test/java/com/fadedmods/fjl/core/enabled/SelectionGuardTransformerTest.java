package com.fadedmods.fjl.core.enabled;

import com.fadedmods.fjl.api.*;
import com.fadedmods.fjl.core.discovery.DiscoveredPlugin;
import com.fadedmods.fjl.core.log.FJLLoggerImpl;
import com.fadedmods.fjl.core.plugin.PluginContainerImpl;
import org.junit.jupiter.api.BeforeEach;
import org.junit.jupiter.api.Test;
import org.junit.jupiter.api.io.TempDir;
import org.objectweb.asm.ClassWriter;
import org.objectweb.asm.Label;
import org.objectweb.asm.MethodVisitor;
import org.objectweb.asm.Opcodes;
import zombie.network.GameClient;

import java.lang.reflect.Method;
import java.nio.file.Path;
import java.util.List;
import java.util.Map;

import static org.junit.jupiter.api.Assertions.*;

public class SelectionGuardTransformerTest {
    @TempDir Path temp;
    public enum State { Finish, Exit }
    private final FJLLoggerImpl logger = FJLLoggerImpl.bootstrap(false);

    @BeforeEach
    void reset() {
        MultiplayerSelectionGuard.clearPending();
        zombie.Lua.LuaEventManager.events.clear();
        GameClient.connection.reason = null;
        GameClient.instance.serverMods.clear();
        GameClient.ip = "127.0.0.1";
        GameClient.port = 16261;
    }

    @Test
    void transformedFinishBlocksBeforeWorldReadAndPreservesRestartTarget() throws Exception {
        configureSession(true);
        Object state = fixture();
        callFinish(state);
        assertFalse(state.getClass().getField("worldRead").getBoolean(state));
        var field = state.getClass().getDeclaredField("state");
        field.setAccessible(true);
        assertEquals(State.Exit, field.get(state));
        assertEquals("FJLJavaSelectionMismatch", GameClient.connection.reason);
        assertEquals("server|127.0.0.1:16261", MultiplayerSelectionGuard.getPendingTarget());
        assertTrue(MultiplayerSelectionGuard.getPendingMessage().contains("Restart to activate Java"));
        assertEquals(List.of("OnConnectFailed", "OnConnectionStateChanged"), zombie.Lua.LuaEventManager.events);
        assertEquals("Disconnected", zombie.Lua.LuaEventManager.argument);
    }

    @Test
    void compatibleFinishReachesWorldReadWithoutDisconnect() throws Exception {
        configureSession(false);
        Object state = fixture();
        callFinish(state);
        assertTrue(state.getClass().getField("worldRead").getBoolean(state));
        assertNull(GameClient.connection.reason);
        assertEquals("", MultiplayerSelectionGuard.getPendingMessage());
        assertTrue(zombie.Lua.LuaEventManager.events.isEmpty());
    }

    @Test
    void compatibleSteamJoinDoesNotRequireAReconnectAddress() throws Exception {
        configureSession(false);
        GameClient.ip = "";
        Object state = fixture();
        callFinish(state);
        assertTrue(state.getClass().getField("worldRead").getBoolean(state));
        assertNull(GameClient.connection.reason);
    }

    @Test
    void mismatchedSteamJoinOffersSafeManualRejoinWithoutInventingAnEndpoint() throws Exception {
        configureSession(true);
        GameClient.ip = "76561199999999999";
        Object state = fixture();
        callFinish(state);
        assertFalse(state.getClass().getField("worldRead").getBoolean(state));
        assertEquals("server", MultiplayerSelectionGuard.getPendingTarget());
        assertTrue(MultiplayerSelectionGuard.getPendingMessage().contains("rejoin this server manually"));
        assertEquals("server", MultiplayerSelectionGuard.reconnectTarget("host';calc", 16261));
    }

    private void configureSession(boolean mismatch) {
        EnabledModResolver resolver = new EnabledModResolver(logger, temp.resolve("profiles"), temp,
                "default", "", FJLEnvironment.CLIENT);
        PluginManifest manifest = new PluginManifest(1, "test.stale", "Stale Java", FJLVersion.parse("1.0.0"),
                "", List.of(), PluginEnvironment.BOTH, FJLVersion.parse("0.1.0"), List.of("42.20.*"),
                Map.of("common", List.of("test.Entry")), Map.of(), Map.of(), Map.of(), List.of(), false, true);
        PluginContainerImpl container = new PluginContainerImpl(new DiscoveredPlugin(
                temp.resolve("stale.jar"), manifest, "sha", "test", false));
        container.setState(PluginState.LOADED);
        PluginSelectionSession.INSTANCE.configure(resolver, List::of, mismatch ? List.of(container) : List.of(),
                temp, FJLEnvironment.CLIENT);
    }

    private Object fixture() throws Exception {
        ClassWriter writer = new ClassWriter(ClassWriter.COMPUTE_FRAMES | ClassWriter.COMPUTE_MAXS);
        String owner = SelectionGuardTransformer.TARGET;
        String stateType = org.objectweb.asm.Type.getDescriptor(State.class);
        writer.visit(Opcodes.V25, Opcodes.ACC_PUBLIC, owner, null, "java/lang/Object", null);
        writer.visitField(Opcodes.ACC_PRIVATE, "state", stateType, null, null).visitEnd();
        writer.visitField(Opcodes.ACC_PUBLIC, "worldRead", "Z", null, null).visitEnd();
        MethodVisitor init = writer.visitMethod(Opcodes.ACC_PUBLIC, "<init>", "()V", null, null);
        init.visitCode();
        init.visitVarInsn(Opcodes.ALOAD, 0);
        init.visitMethodInsn(Opcodes.INVOKESPECIAL, "java/lang/Object", "<init>", "()V", false);
        init.visitVarInsn(Opcodes.ALOAD, 0);
        init.visitFieldInsn(Opcodes.GETSTATIC, org.objectweb.asm.Type.getInternalName(State.class), "Finish", stateType);
        init.visitFieldInsn(Opcodes.PUTFIELD, owner, "state", stateType);
        init.visitInsn(Opcodes.RETURN);
        init.visitMaxs(0, 0);
        init.visitEnd();
        MethodVisitor receive = writer.visitMethod(Opcodes.ACC_PRIVATE, "receiveStartLocation",
                "(Lzombie/core/network/ByteBufferReader;)V", null, null);
        receive.visitCode();
        receive.visitVarInsn(Opcodes.ALOAD, 0);
        receive.visitInsn(Opcodes.ICONST_1);
        receive.visitFieldInsn(Opcodes.PUTFIELD, owner, "worldRead", "Z");
        receive.visitInsn(Opcodes.RETURN);
        receive.visitMaxs(0, 0);
        receive.visitEnd();
        MethodVisitor finish = writer.visitMethod(Opcodes.ACC_PRIVATE, "Finish", "()V", null, null);
        finish.visitCode();
        finish.visitVarInsn(Opcodes.ALOAD, 0);
        finish.visitInsn(Opcodes.ACONST_NULL);
        finish.visitMethodInsn(Opcodes.INVOKEVIRTUAL, owner, "receiveStartLocation",
                "(Lzombie/core/network/ByteBufferReader;)V", false);
        // Preserve an existing branch/frame too; inserted guard frames must remain valid to the JVM.
        finish.visitInsn(Opcodes.ICONST_1);
        Label end = new Label();
        finish.visitJumpInsn(Opcodes.IFEQ, end);
        finish.visitInsn(Opcodes.RETURN);
        finish.visitLabel(end);
        finish.visitInsn(Opcodes.RETURN);
        finish.visitMaxs(0, 0);
        finish.visitEnd();
        writer.visitEnd();
        byte[] bytes = new SelectionGuardTransformer(logger).apply(writer.toByteArray());
        Class<?> type = new ClassLoader(getClass().getClassLoader()) {
            Class<?> define() { return defineClass(owner.replace('/', '.'), bytes, 0, bytes.length); }
        }.define();
        return type.getConstructor().newInstance();
    }

    private static void callFinish(Object fixture) throws Exception {
        Method method = fixture.getClass().getDeclaredMethod("Finish");
        method.setAccessible(true);
        method.invoke(fixture);
    }
}
