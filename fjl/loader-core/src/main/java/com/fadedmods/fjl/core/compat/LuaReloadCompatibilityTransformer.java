package com.fadedmods.fjl.core.compat;

import com.fadedmods.fjl.api.FJLLogger;
import org.objectweb.asm.ClassReader;
import org.objectweb.asm.ClassWriter;
import org.objectweb.asm.Opcodes;
import org.objectweb.asm.tree.AbstractInsnNode;
import org.objectweb.asm.tree.ClassNode;
import org.objectweb.asm.tree.FieldInsnNode;
import org.objectweb.asm.tree.MethodInsnNode;

import java.lang.instrument.ClassFileTransformer;
import java.security.ProtectionDomain;
import java.util.Set;

/** Leave anonymous callbacks registered when Kahlua reroutes callbacks for a source file. */
public final class LuaReloadCompatibilityTransformer implements ClassFileTransformer {
    private static final Set<String> TARGETS = Set.of("zombie/Lua/LuaEventManager", "zombie/Lua/MapObjects");
    private static final String REROUTE = "(Lse/krka/kahlua/vm/Prototype;Lse/krka/kahlua/vm/LuaClosure;)V";
    private static final String STRING = "Ljava/lang/String;";
    private final FJLLogger logger;

    public LuaReloadCompatibilityTransformer(FJLLogger logger) {
        this.logger = logger;
    }

    @Override
    public byte[] transform(ClassLoader loader, String name, Class<?> type, ProtectionDomain domain, byte[] bytes) {
        if (name == null || !TARGETS.contains(name)) return null;
        try {
            return apply(name, bytes);
        } catch (RuntimeException failure) {
            logger.error("Lua callback reload compatibility unavailable in " + name, failure);
            return null;
        }
    }

    private byte[] apply(String name, byte[] bytes) {
        ClassNode node = new ClassNode();
        new ClassReader(bytes).accept(node, 0);
        if (!name.equals(node.name)) return null;

        MethodInsnNode sourceComparison = null;
        for (var method : node.methods) {
            if (!"reroute".equals(method.name) || !REROUTE.equals(method.desc)) continue;
            for (var instruction : method.instructions) {
                if (instruction instanceof MethodInsnNode call && call.getOpcode() == Opcodes.INVOKEVIRTUAL
                        && "java/lang/String".equals(call.owner) && "equals".equals(call.name)
                        && "(Ljava/lang/Object;)Z".equals(call.desc) && readsSourceFilename(previousInstruction(call))) {
                    if (sourceComparison != null) return null;
                    sourceComparison = call;
                }
            }
        }
        if (sourceComparison == null) return null;

        // The replacement consumes the same two references and returns the same boolean.
        sourceComparison.setOpcode(Opcodes.INVOKESTATIC);
        sourceComparison.owner = "com/fadedmods/fjl/core/compat/LuaReloadCompatibilityTransformer";
        sourceComparison.name = "sameSourceFile";
        sourceComparison.desc = "(Ljava/lang/String;Ljava/lang/String;)Z";
        ClassWriter writer = new ClassWriter(0);
        node.accept(writer);
        logger.info("Installed Lua callback reload compatibility in " + name);
        return writer.toByteArray();
    }

    private static AbstractInsnNode previousInstruction(AbstractInsnNode instruction) {
        var previous = instruction.getPrevious();
        while (previous != null && previous.getOpcode() < 0) previous = previous.getPrevious();
        return previous;
    }

    private static boolean readsSourceFilename(AbstractInsnNode instruction) {
        if (instruction instanceof MethodInsnNode call) {
            return call.getOpcode() == Opcodes.INVOKEVIRTUAL && "se/krka/kahlua/vm/ChunkOrigin".equals(call.owner)
                    && "filename".equals(call.name) && ("()" + STRING).equals(call.desc);
        }
        return instruction instanceof FieldInsnNode field && field.getOpcode() == Opcodes.GETFIELD
                && "se/krka/kahlua/vm/Prototype".equals(field.owner) && "filename".equals(field.name)
                && STRING.equals(field.desc);
    }

    public static boolean sameSourceFile(String registeredFilename, String reloadedFilename) {
        return registeredFilename != null && registeredFilename.equals(reloadedFilename);
    }
}
