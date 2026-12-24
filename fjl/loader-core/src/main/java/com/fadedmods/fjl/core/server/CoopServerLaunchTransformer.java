package com.fadedmods.fjl.core.server;

import com.fadedmods.fjl.api.FJLLogger;
import org.objectweb.asm.ClassReader;
import org.objectweb.asm.ClassWriter;
import org.objectweb.asm.Opcodes;
import org.objectweb.asm.tree.AbstractInsnNode;
import org.objectweb.asm.tree.ClassNode;
import org.objectweb.asm.tree.LdcInsnNode;
import org.objectweb.asm.tree.MethodInsnNode;
import org.objectweb.asm.tree.MethodNode;

import java.lang.instrument.ClassFileTransformer;
import java.security.ProtectionDomain;
import java.util.ArrayList;
import java.util.List;

/** Build 42's co-op launcher starts a new JVM without copying the parent's agents. */
public final class CoopServerLaunchTransformer implements ClassFileTransformer {
    public static final String TARGET = "zombie/network/CoopMaster";
    static final String HELPER = "com/fadedmods/fjl/core/server/CoopServerLaunch";
    static final String LAUNCH_DESCRIPTOR = "(Ljava/lang/String;Ljava/lang/String;IZ)V";
    private final FJLLogger logger;

    public CoopServerLaunchTransformer(FJLLogger logger) { this.logger = logger; }

    @Override
    public byte[] transform(ClassLoader loader, String name, Class<?> redefined,
                            ProtectionDomain domain, byte[] bytes) {
        if (!TARGET.equals(name)) return null;
        try {
            return apply(bytes);
        } catch (RuntimeException failure) {
            logger.error("Cannot install FJL co-op child launch hook", failure);
            return new byte[]{0};
        }
    }

    public byte[] apply(byte[] bytes) {
        ClassNode node = new ClassNode();
        new ClassReader(bytes).accept(node, 0);
        if (!TARGET.equals(node.name)) throw new IllegalArgumentException("Unexpected co-op launcher class");
        MethodNode launch = node.methods.stream().filter(method -> method.name.equals("launchServer")
                        && method.desc.equals(LAUNCH_DESCRIPTOR) && (method.access & Opcodes.ACC_STATIC) == 0)
                .findFirst().orElseThrow(() -> new IllegalStateException("Co-op launchServer descriptor changed"));
        List<MethodInsnNode> starts = new ArrayList<>();
        boolean gameServer = false;
        boolean serverName = false;
        for (AbstractInsnNode instruction : launch.instructions) {
            if (instruction instanceof LdcInsnNode constant) {
                gameServer |= "zombie.network.GameServer".equals(constant.cst);
                serverName |= "-servername".equals(constant.cst);
            }
            if (!(instruction instanceof MethodInsnNode call)) continue;
            if (call.owner.equals(HELPER) && call.name.equals("prepare")) return bytes;
            if (call.getOpcode() == Opcodes.INVOKEVIRTUAL && call.owner.equals("java/lang/ProcessBuilder")
                    && call.name.equals("start") && call.desc.equals("()Ljava/lang/Process;")) starts.add(call);
        }
        if (!gameServer || !serverName || starts.size() != 1) {
            throw new IllegalStateException("Co-op child launch fingerprint changed");
        }
        launch.instructions.insertBefore(starts.getFirst(), new MethodInsnNode(Opcodes.INVOKESTATIC, HELPER,
                "prepare", "(Ljava/lang/ProcessBuilder;)Ljava/lang/ProcessBuilder;", false));
        // Stack shape and every original frame remain intact; do not resolve any game classes.
        ClassWriter writer = new ClassWriter(ClassWriter.COMPUTE_MAXS);
        node.accept(writer);
        return writer.toByteArray();
    }
}
