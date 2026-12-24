package com.fadedmods.fjl.core.compat.zombiebuddy;

import com.fadedmods.fjl.api.FJLLogger;
import org.objectweb.asm.*;
import org.objectweb.asm.commons.AnalyzerAdapter;
import org.objectweb.asm.tree.*;
import java.lang.instrument.ClassFileTransformer;
import java.security.ProtectionDomain;
import java.util.ArrayList;
import java.util.IdentityHashMap;
import java.util.List;
import java.util.Map;

/** Build 42 dependency and Lua exposure hooks, applied before either PZ class initializes. */
final class ZombieBuddyGameHooks implements ClassFileTransformer {
    static final String MOD = "zombie/gameStates/ChooseGameInfo$Mod";
    static final String EXPOSER = "zombie/Lua/LuaManager$Exposer";
    static final String FILE_SYSTEM = "zombie/ZomboidFileSystem";
    static final String LUA_MANAGER = "zombie/Lua/LuaManager";
    static final String LOAD_MODS_ARRAY_LIST = "(Ljava/util/ArrayList;)V";
    static final String LOAD_MODS_LIST = "(Ljava/util/List;)V";
    private static final String RUNTIME = "com/fadedmods/fjl/core/compat/zombiebuddy/ZombieBuddyRuntime";
    private final FJLLogger logger;
    ZombieBuddyGameHooks(FJLLogger logger) { this.logger = logger; }

    @Override public byte[] transform(ClassLoader loader, String name, Class<?> redefined,
                                     ProtectionDomain domain, byte[] bytes) {
        if (!MOD.equals(name) && !EXPOSER.equals(name) && !FILE_SYSTEM.equals(name) && !LUA_MANAGER.equals(name)) return null;
        try {
            ClassNode node = new ClassNode();
            new ClassReader(bytes).accept(node, ClassReader.EXPAND_FRAMES);
            int changed = 0;
            for (MethodNode method : node.methods) {
                Map<AbstractInsnNode, FrameNode> resumeFrames = LUA_MANAGER.equals(name)
                        && method.name.equals("RunLuaInternal")
                        && method.desc.equals("(Ljava/lang/String;Z)Ljava/lang/Object;")
                        ? resolvedPathFrames(node.name, method) : Map.of();
                if (FILE_SYSTEM.equals(name) && method.name.equals("loadMods")
                        && (LOAD_MODS_ARRAY_LIST.equals(method.desc) || LOAD_MODS_LIST.equals(method.desc))) {
                    InsnList callback = new InsnList();
                    callback.add(new VarInsnNode(Opcodes.ALOAD, (method.access & Opcodes.ACC_STATIC) == 0 ? 1 : 0));
                    callback.add(new MethodInsnNode(Opcodes.INVOKESTATIC, RUNTIME, "onLoadMods", "(Ljava/util/List;)V", false));
                    method.instructions.insert(callback);
                    changed++;
                }
                for (AbstractInsnNode instruction : method.instructions.toArray()) {
                    if (LUA_MANAGER.equals(name) && method.name.equals("RunLuaInternal")
                            && method.desc.equals("(Ljava/lang/String;Z)Ljava/lang/Object;")
                            && instruction instanceof MethodInsnNode call && call.owner.equals(FILE_SYSTEM)
                            && call.name.equals("getString") && call.desc.equals("(Ljava/lang/String;)Ljava/lang/String;")) {
                        // PZ passes relative virtual paths into RunLua. Inspect the resolved mod file
                        // before it is opened, so neither Lua resets nor require() bypass the provider.
                        LabelNode keep = new LabelNode();
                        InsnList callback = new InsnList();
                        callback.add(new InsnNode(Opcodes.DUP));
                        callback.add(new MethodInsnNode(Opcodes.INVOKESTATIC, RUNTIME, "shouldSkipFrameworkLua", "(Ljava/lang/String;)Z", false));
                        callback.add(new JumpInsnNode(Opcodes.IFEQ, keep));
                        callback.add(new InsnNode(Opcodes.POP));
                        callback.add(new InsnNode(Opcodes.ACONST_NULL));
                        callback.add(new InsnNode(Opcodes.ARETURN));
                        callback.add(keep);
                        // An original merge frame at the same offset already describes
                        // every incoming path. Do not emit a second frame at that offset.
                        if (!hasFollowingFrame(call)) callback.add(resumeFrames.get(call));
                        method.instructions.insert(call, callback);
                        changed++;
                    } else if (MOD.equals(name) && instruction instanceof FieldInsnNode field && field.getOpcode() == Opcodes.GETFIELD
                            && field.owner.equals(MOD) && field.name.equals("require") && field.desc.equals("Ljava/util/ArrayList;")) {
                        method.instructions.insertBefore(field, new InsnNode(Opcodes.DUP));
                        method.instructions.insert(field, new MethodInsnNode(Opcodes.INVOKESTATIC, RUNTIME, "filterRequirements",
                                "(Ljava/lang/Object;Ljava/util/ArrayList;)Ljava/util/ArrayList;", false));
                        changed++;
                    } else if (EXPOSER.equals(name) && method.name.equals("exposeAll") && method.desc.equals("()V")
                            && instruction.getOpcode() == Opcodes.RETURN) {
                        method.instructions.insertBefore(instruction, new MethodInsnNode(Opcodes.INVOKESTATIC, RUNTIME,
                                "onExposeAll", "()V", false));
                        changed++;
                    }
                }
            }
            if (changed == 0) throw new IllegalStateException("Verified ZombieBuddy provider hook missing in " + name);
            ClassWriter writer = new ClassWriter(ClassWriter.COMPUTE_MAXS);
            node.accept(writer);
            logger.info("Installed ZombieBuddy provider hook in " + name);
            return writer.toByteArray();
        } catch (Throwable failure) {
            logger.error("ZombieBuddy provider hook failed: " + name, failure);
            // Never corrupt the class: keep the original bytes untransformed.
            return null;
        }
    }

    private static boolean hasFollowingFrame(AbstractInsnNode instruction) {
        for (AbstractInsnNode next = instruction.getNext(); next != null && next.getOpcode() < 0; next = next.getNext())
            if (next instanceof FrameNode) return true;
        return false;
    }

    /** Reuse the precise state of the original method without loading any game classes. */
    private static Map<AbstractInsnNode, FrameNode> resolvedPathFrames(String owner, MethodNode method) {
        AnalyzerAdapter analyzer = new AnalyzerAdapter(owner, method.access, method.name, method.desc, null);
        Map<AbstractInsnNode, FrameNode> result = new IdentityHashMap<>();
        for (AbstractInsnNode instruction : method.instructions) {
            instruction.accept(analyzer);
            if (instruction instanceof MethodInsnNode call && call.owner.equals(FILE_SYSTEM)
                    && call.name.equals("getString") && call.desc.equals("(Ljava/lang/String;)Ljava/lang/String;")) {
                if (analyzer.locals == null || analyzer.stack == null)
                    throw new IllegalStateException("Cannot establish the Lua resolved-path stack frame");
                Object[] locals = frameTypes(analyzer.locals);
                Object[] stack = frameTypes(analyzer.stack);
                result.put(instruction, new FrameNode(Opcodes.F_NEW, locals.length, locals, stack.length, stack));
            }
        }
        return result;
    }

    private static Object[] frameTypes(List<Object> slots) {
        List<Object> types = new ArrayList<>();
        for (int index = 0; index < slots.size(); index++) {
            Object type = slots.get(index);
            // An uninitialized object needs its exact NEW label. Never guess a type
            // if a future game build moves path resolution into a constructor call.
            if (type instanceof Label) throw new IllegalStateException("Uninitialized object at Lua provider hook");
            types.add(type);
            if (Opcodes.LONG.equals(type) || Opcodes.DOUBLE.equals(type)) {
                if (++index >= slots.size() || !Opcodes.TOP.equals(slots.get(index)))
                    throw new IllegalStateException("Invalid two-slot value at Lua provider hook");
            }
        }
        return types.toArray();
    }
}
