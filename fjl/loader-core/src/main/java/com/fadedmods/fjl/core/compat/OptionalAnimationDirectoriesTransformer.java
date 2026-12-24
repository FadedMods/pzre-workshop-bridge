package com.fadedmods.fjl.core.compat;

import com.fadedmods.fjl.api.FJLLogger;
import org.objectweb.asm.ClassReader;
import org.objectweb.asm.ClassWriter;
import org.objectweb.asm.Opcodes;
import org.objectweb.asm.tree.ClassNode;
import org.objectweb.asm.tree.MethodInsnNode;
import java.lang.instrument.ClassFileTransformer;
import java.security.ProtectionDomain;

/** Scope the optional-directory handling to AdvancedAnimator's collection walker. */
public final class OptionalAnimationDirectoriesTransformer implements ClassFileTransformer {
    public static final String TARGET = "zombie/core/skinnedmodel/advancedanimation/AdvancedAnimator";
    private static final String DESC = "(Ljava/nio/file/Path;Ljava/nio/file/FileVisitor;)Ljava/nio/file/Path;";
    private final FJLLogger logger;
    public OptionalAnimationDirectoriesTransformer(FJLLogger logger) { this.logger = logger; }

    @Override public byte[] transform(ClassLoader loader, String name, Class<?> type,
                                      ProtectionDomain domain, byte[] bytes) {
        if (!TARGET.equals(name)) return null;
        try { return apply(bytes); }
        catch (RuntimeException failure) {
            logger.error("Optional animation directory compatibility unavailable; retaining engine walker", failure);
            return null;
        }
    }

    public byte[] apply(byte[] bytes) {
        ClassNode node = new ClassNode();
        new ClassReader(bytes).accept(node, 0);
        if (!TARGET.equals(node.name)) throw new IllegalArgumentException("Unexpected animation class");
        int changed = 0;
        for (var method : node.methods) {
            if (!"searchFolders".equals(method.name)
                    || !"(Ljava/net/URI;Ljava/nio/file/Path;)Ljava/util/List;".equals(method.desc)) continue;
            for (var instruction : method.instructions) {
                if (instruction instanceof MethodInsnNode call && call.getOpcode() == Opcodes.INVOKESTATIC
                        && "java/nio/file/Files".equals(call.owner) && "walkFileTree".equals(call.name)
                        && DESC.equals(call.desc)) {
                    call.owner = "com/fadedmods/fjl/core/compat/OptionalAnimationDirectories";
                    changed++;
                }
            }
        }
        if (changed == 0) return null;
        ClassWriter writer = new ClassWriter(0);
        node.accept(writer);
        logger.info("Installed optional mod animation-directory compatibility in " + node.name);
        return writer.toByteArray();
    }
}
