package com.fadedmods.fjl.core.enabled;

import com.fadedmods.fjl.api.FJLLogger;
import org.objectweb.asm.ClassReader;
import org.objectweb.asm.ClassWriter;
import org.objectweb.asm.Opcodes;
import org.objectweb.asm.Type;
import org.objectweb.asm.tree.*;

import java.lang.instrument.ClassFileTransformer;
import java.security.ProtectionDomain;

/** Verified Build 42.20 entrypoints, guarded before save-directory writes or world-loader setup. */
public final class WorldSelectionGuardTransformer implements ClassFileTransformer {
    public static final String CREATE_TARGET = "zombie/Lua/LuaManager$GlobalObject";
    public static final String LOAD_TARGET = "zombie/gameStates/GameLoadingState";
    private final FJLLogger logger;

    public WorldSelectionGuardTransformer(FJLLogger logger) { this.logger = logger; }

    @Override
    public byte[] transform(ClassLoader loader, String name, Class<?> redefined,
                            ProtectionDomain domain, byte[] bytes) {
        if (!CREATE_TARGET.equals(name) && !LOAD_TARGET.equals(name)) return null;
        try {
            return apply(bytes);
        } catch (RuntimeException failure) {
            logger.error("Cannot install final Java world-selection guard for " + name, failure);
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
        boolean create = CREATE_TARGET.equals(node.name);
        if (!create && !LOAD_TARGET.equals(node.name)) throw new IllegalArgumentException("Unexpected world guard class");
        String methodName = create ? "createWorld" : "enter";
        String descriptor = create ? "(Ljava/lang/String;)V" : "()V";
        MethodNode method = node.methods.stream()
                .filter(candidate -> candidate.name.equals(methodName) && candidate.desc.equals(descriptor)
                        && ((candidate.access & Opcodes.ACC_STATIC) != 0) == create)
                .findFirst().orElseThrow(() -> new IllegalStateException("World entrypoint descriptor changed"));
        String fingerprintOwner = create ? "zombie/savefile/SavefileNaming" : "zombie/Lua/LuaManager";
        String fingerprintName = create ? "ensureSubdirectoriesExist" : "LoadDirBase";
        boolean fingerprint = false;
        for (AbstractInsnNode instruction : method.instructions) {
            if (!(instruction instanceof MethodInsnNode call)) continue;
            if (call.owner.equals("com/fadedmods/fjl/core/enabled/SingleplayerSelectionGuard")
                    && call.name.equals("requireCompatible")) return bytes;
            if (call.owner.equals(fingerprintOwner) && call.name.equals(fingerprintName)
                    && call.desc.equals("(Ljava/lang/String;)V")) fingerprint = true;
        }
        if (!fingerprint) throw new IllegalStateException("World entrypoint fingerprint changed");
        InsnList guard = new InsnList();
        guard.add(new LdcInsnNode(Type.getObjectType(node.name)));
        guard.add(new MethodInsnNode(Opcodes.INVOKESTATIC,
                "com/fadedmods/fjl/core/enabled/SingleplayerSelectionGuard", "requireCompatible", "(Ljava/lang/Class;)V", false));
        method.instructions.insert(guard);
        ClassWriter writer = new ClassWriter(ClassWriter.COMPUTE_MAXS);
        node.accept(writer);
        if (log) logger.info("Installed final Java selection guard in " + node.name + "#" + methodName + descriptor);
        return writer.toByteArray();
    }
}
