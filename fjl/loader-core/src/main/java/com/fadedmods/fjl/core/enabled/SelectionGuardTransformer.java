package com.fadedmods.fjl.core.enabled;

import com.fadedmods.fjl.api.FJLLogger;
import org.objectweb.asm.ClassReader;
import org.objectweb.asm.ClassWriter;
import org.objectweb.asm.Opcodes;
import org.objectweb.asm.tree.*;

import java.lang.instrument.ClassFileTransformer;
import java.security.ProtectionDomain;

/** Build 42.20 hook: CheckMods populates serverMods, then Finish first consumes world state. */
public final class SelectionGuardTransformer implements ClassFileTransformer {
    public static final String TARGET = "zombie/gameStates/ConnectToServerState";
    private final FJLLogger logger;

    public SelectionGuardTransformer(FJLLogger logger) {
        this.logger = logger;
    }

    @Override
    public byte[] transform(ClassLoader loader, String className, Class<?> redefining,
                            ProtectionDomain domain, byte[] bytes) {
        if (!TARGET.equals(className)) return null;
        try {
            return apply(bytes);
        } catch (RuntimeException failure) {
            logger.error("Cannot install the pre-world multiplayer Java selection guard", failure);
            // Instrumentation ignores transformer exceptions. Reject the class definition instead.
            return new byte[]{0};
        }
    }

    public byte[] apply(byte[] bytes) {
        return apply(bytes, true);
    }

    public void verify(byte[] bytes) {
        apply(bytes, false);
    }

    private byte[] apply(byte[] bytes, boolean log) {
        ClassNode node = new ClassNode();
        new ClassReader(bytes).accept(node, 0);
        if (!TARGET.equals(node.name)) throw new IllegalArgumentException("Unexpected selection guard class");
        MethodNode finish = node.methods.stream()
                .filter(method -> method.name.equals("Finish") && method.desc.equals("()V")
                        && (method.access & Opcodes.ACC_STATIC) == 0)
                .findFirst().orElseThrow(() -> new IllegalStateException("ConnectToServerState.Finish()V is missing"));
        boolean fingerprint = false;
        for (AbstractInsnNode instruction : finish.instructions) {
            if (instruction instanceof MethodInsnNode call && call.owner.equals(TARGET)
                    && call.name.equals("receiveStartLocation")
                    && call.desc.equals("(Lzombie/core/network/ByteBufferReader;)V")) fingerprint = true;
            if (instruction instanceof MethodInsnNode call
                    && call.owner.equals("com/fadedmods/fjl/core/enabled/MultiplayerSelectionGuard")
                    && call.name.equals("allow")) return bytes;
        }
        if (!fingerprint) throw new IllegalStateException("ConnectToServerState.Finish world-state fingerprint changed");
        LabelNode admitted = new LabelNode();
        InsnList guard = new InsnList();
        guard.add(new VarInsnNode(Opcodes.ALOAD, 0));
        guard.add(new MethodInsnNode(Opcodes.INVOKESTATIC,
                "com/fadedmods/fjl/core/enabled/MultiplayerSelectionGuard", "allow", "(Ljava/lang/Object;)Z", false));
        guard.add(new JumpInsnNode(Opcodes.IFNE, admitted));
        guard.add(new InsnNode(Opcodes.RETURN));
        guard.add(admitted);
        guard.add(new FrameNode(Opcodes.F_SAME, 0, null, 0, null));
        finish.instructions.insert(guard);
        ClassWriter writer = new ClassWriter(ClassWriter.COMPUTE_MAXS);
        node.accept(writer);
        if (log) logger.info("Installed pre-world Java selection guard in ConnectToServerState.Finish()V");
        return writer.toByteArray();
    }
}
