package com.fadedmods.fjl.transform;

import com.fadedmods.fjl.api.FJLGameBuild;
import com.fadedmods.fjl.api.FJLLogger;
import com.fadedmods.fjl.api.PluginManifest;
import com.fadedmods.fjl.transform.compat.CompatibilityRegistry;
import com.fadedmods.fjl.transform.compat.HookDefinition;
import org.objectweb.asm.ClassReader;
import org.objectweb.asm.ClassWriter;
import org.objectweb.asm.Opcodes;
import org.objectweb.asm.tree.AbstractInsnNode;
import org.objectweb.asm.tree.ClassNode;
import org.objectweb.asm.tree.InsnList;
import org.objectweb.asm.tree.LdcInsnNode;
import org.objectweb.asm.tree.MethodInsnNode;
import org.objectweb.asm.tree.MethodNode;
import org.objectweb.asm.tree.VarInsnNode;

import java.io.IOException;
import java.lang.instrument.ClassFileTransformer;
import java.lang.instrument.IllegalClassFormatException;
import java.nio.file.Files;
import java.nio.file.Path;
import java.security.ProtectionDomain;
import java.util.ArrayList;
import java.util.List;
import java.util.Map;
import java.util.concurrent.ConcurrentHashMap;
import java.util.concurrent.CopyOnWriteArrayList;

/**
 * ASM-based ClassFileTransformer with build-specific compatibility registry.
 */
public final class TransformEngine implements ClassFileTransformer {

    private final FJLLogger logger;
    private final FJLGameBuild gameBuild;
    private final boolean exportTransformed;
    private final Path exportDir;
    private final InstalledClassOverrideStage overrideStage;
    private final CompatibilityRegistry registry;
    private final Map<String, List<HookDefinition>> hooksByClass = new ConcurrentHashMap<>();
    private final List<String> results = new CopyOnWriteArrayList<>();
    private final List<PluginManifest> transformingPlugins = new ArrayList<>();

    public TransformEngine(FJLLogger logger, FJLGameBuild gameBuild, boolean exportTransformed, Path loaderHome) {
        this(logger, gameBuild, exportTransformed, loaderHome, null);
    }

    public TransformEngine(FJLLogger logger, FJLGameBuild gameBuild, boolean exportTransformed, Path loaderHome, Path gameRoot) {
        this(logger, gameBuild, exportTransformed, loaderHome, gameRoot, new InstalledClassOverrideStage(logger, gameRoot));
    }

    public TransformEngine(FJLLogger logger, FJLGameBuild gameBuild, boolean exportTransformed, Path loaderHome,
                           Path gameRoot, InstalledClassOverrideStage overrideStage) {
        this.logger = logger;
        this.gameBuild = gameBuild;
        this.exportTransformed = exportTransformed;
        this.exportDir = loaderHome.resolve("export").resolve("transformed");
        this.overrideStage = java.util.Objects.requireNonNull(overrideStage);
        this.registry = CompatibilityRegistry.load(logger, gameBuild, gameRoot == null ? Path.of(".") : gameRoot);
        for (HookDefinition hook : registry.getHooks()) {
            hooksByClass.computeIfAbsent(hook.className().replace('.', '/'), k -> new ArrayList<>()).add(hook);
            logger.debug("Registered compat hook for " + hook.className() + "#" + hook.methodName());
        }
    }

    public void registerPlugin(PluginManifest manifest) {
        if (manifest.isTransforming()) {
            transformingPlugins.add(manifest);
        }
    }

    /**
     * The early, retransformation-incapable stage that selects installed loose class files.
     * Register it before any Mixin transformer; this engine consumes whatever bytes it receives.
     */
    public InstalledClassOverrideStage installedClassOverrideStage() {
        return overrideStage;
    }

    public List<String> getResults() {
        return List.copyOf(results);
    }

    public CompatibilityRegistry getCompatibilityRegistry() {
        return registry;
    }

    /** Check the same target contract that will be applied to the bytes at class definition. */
    public static void verifyHook(HookDefinition hook, byte[] bytes) {
        ClassNode node = new ClassNode();
        new ClassReader(bytes).accept(node, ClassReader.SKIP_DEBUG | ClassReader.SKIP_FRAMES);
        compatibleMethod(node, hook);
    }

    @Override
    public byte[] transform(
            ClassLoader loader,
            String className,
            Class<?> classBeingRedefined,
            ProtectionDomain protectionDomain,
            byte[] classfileBuffer
    ) throws IllegalClassFormatException {
        if (className == null || classfileBuffer == null) {
            return null;
        }

        // Never transform loader internals / JDK (allow com/fadedmods/fjl/it/ fixtures)
        if (InstalledClassOverrideStage.excluded(className)) {
            return null;
        }

        // Installed class overrides are selected by InstalledClassOverrideStage before Mixin runs.
        // This stage only transforms the bytes it receives, so it never discards Mixin changes.
        List<HookDefinition> hooks = hooksByClass.get(className);
        if (hooks == null || hooks.isEmpty()) {
            return null;
        }

        try {
            ClassReader reader = new ClassReader(classfileBuffer);
            ClassNode node = new ClassNode();
            reader.accept(node, ClassReader.EXPAND_FRAMES);

            boolean modified = false;
            for (HookDefinition hook : hooks) {
                MethodNode method;
                try {
                    method = compatibleMethod(node, hook);
                } catch (IllegalArgumentException failure) {
                    String msg = failure.getMessage() + " (build=" + gameBuild + ", note=" + hook.note() + ")";
                    results.add("FAIL:" + msg);
                    if (hook.required()) {
                        logger.error(msg);
                        throw new IllegalClassFormatException(msg);
                    }
                    logger.warn(msg);
                    continue;
                }
                applyHook(method, hook);
                modified = true;
                results.add("OK:" + hook.className() + "#" + hook.methodName());
                logger.info("Applied transform hook " + hook.id() + " to " + className + "#" + hook.methodName());
            }

            if (!modified) {
                return null;
            }

            ClassWriter writer = new ClassWriter(ClassWriter.COMPUTE_MAXS);
            node.accept(writer);
            byte[] out = writer.toByteArray();
            if (exportTransformed) {
                export(className, out);
            }
            return out;
        } catch (IllegalClassFormatException e) {
            throw e;
        } catch (Exception e) {
            logger.error("Transform failed for " + className, e);
            throw new IllegalClassFormatException("Transform failed for " + className + ": " + e.getMessage());
        }
    }

    private static InsnList createPrintln(String message) {
        InsnList list = new InsnList();
        list.add(new org.objectweb.asm.tree.FieldInsnNode(
                Opcodes.GETSTATIC, "java/lang/System", "out", "Ljava/io/PrintStream;"));
        list.add(new LdcInsnNode(message));
        list.add(new MethodInsnNode(
                Opcodes.INVOKEVIRTUAL, "java/io/PrintStream", "println", "(Ljava/lang/String;)V", false));
        return list;
    }

    private void applyHook(MethodNode method, HookDefinition hook) {
        // Core bootstrap: inject a static callback at method entry for known FJL hooks
        if ("fjl.game_ready_marker".equals(hook.id()) || hook.insertMode() == HookDefinition.InsertMode.HEAD_LOG) {
            method.instructions.insert(createPrintln("[FJL] hook:" + hook.id()));
            return;
        }
        if (hook.insertMode() == HookDefinition.InsertMode.HEAD_CALLBACK) {
            InsnList list = new InsnList();
            list.add(new MethodInsnNode(
                    Opcodes.INVOKESTATIC,
                    "com/fadedmods/fjl/core/bridge/GameReadyBridge",
                    "onGameReady",
                    "()V",
                    false
            ));
            method.instructions.insert(list);
            return;
        }
        if (hook.insertMode() == HookDefinition.InsertMode.RETURN_LUA_BRIDGE_CALLBACK) {
            List<AbstractInsnNode> returns = new ArrayList<>();
            for (AbstractInsnNode instruction = method.instructions.getFirst();
                 instruction != null; instruction = instruction.getNext()) {
                if (instruction.getOpcode() == Opcodes.ARETURN) {
                    returns.add(instruction);
                }
            }
            for (AbstractInsnNode returnInstruction : returns) {
                InsnList callback = new InsnList();
                // The return value remains below the loaded filename on the operand stack.
                callback.add(new VarInsnNode(Opcodes.ALOAD, 0));
                callback.add(new MethodInsnNode(
                        Opcodes.INVOKESTATIC,
                        "com/fadedmods/fjl/core/bridge/LuaBridgeBootstrap",
                        "onLuaFileLoaded",
                        "(Ljava/lang/String;)V",
                        false
                ));
                method.instructions.insertBefore(returnInstruction, callback);
            }
            return;
        }
        // Default: log marker at head
        method.instructions.insert(createPrintln("[FJL] hook:" + hook.id()));
    }

    private static MethodNode compatibleMethod(ClassNode node, HookDefinition hook) {
        String target = hook.className() + "#" + hook.methodName() + hook.methodDescriptor();
        if (!node.name.equals(hook.className().replace('.', '/'))) {
            throw new IllegalArgumentException("Wrong class for hook " + target);
        }
        MethodNode method = node.methods.stream().filter(m -> m.name.equals(hook.methodName())
                        && ("*".equals(hook.methodDescriptor()) || m.desc.equals(hook.methodDescriptor())))
                .findFirst().orElseThrow(() -> new IllegalArgumentException("Hook target missing: " + target));
        String fingerprint = hook.fingerprint();
        boolean bridge = hook.insertMode() == HookDefinition.InsertMode.RETURN_LUA_BRIDGE_CALLBACK;
        if (fingerprint != null && !fingerprint.isBlank()) {
            int matches = fingerprintMatches(method, fingerprint);
            if (matches == 0 || (bridge && matches != 1)) {
                throw new IllegalArgumentException("Bytecode fingerprint mismatch for " + target
                        + " (matched " + matches + " times: " + fingerprint + ")");
            }
        }
        if (bridge && ((method.access & Opcodes.ACC_STATIC) == 0
                || !method.desc.equals("(Ljava/lang/String;Z)Ljava/lang/Object;")
                || java.util.Arrays.stream(method.instructions.toArray()).noneMatch(i -> i.getOpcode() == Opcodes.ARETURN))) {
            throw new IllegalArgumentException("Unexpected Lua bridge method shape: " + target);
        }
        return method;
    }

    private static int fingerprintMatches(MethodNode method, String fingerprint) {
        int matches = 0;
        if (fingerprint.startsWith("ldc:")) {
            String expected = fingerprint.substring(4);
            for (AbstractInsnNode insn = method.instructions.getFirst(); insn != null; insn = insn.getNext()) {
                if (insn instanceof LdcInsnNode ldc && expected.equals(String.valueOf(ldc.cst))) {
                    matches++;
                }
            }
            return matches;
        }
        if (fingerprint.startsWith("invoke:")) {
            String expected = fingerprint.substring("invoke:".length());
            for (AbstractInsnNode insn = method.instructions.getFirst(); insn != null; insn = insn.getNext()) {
                if (insn instanceof MethodInsnNode invocation) {
                    String actual = invocation.owner + "#" + invocation.name + "#" + invocation.desc;
                    if (expected.equals(actual)) {
                        matches++;
                    }
                }
            }
            return matches;
        }
        return method.desc.contains(fingerprint) || method.name.contains(fingerprint) ? 1 : 0;
    }

    private void export(String className, byte[] bytes) {
        try {
            Path out = exportDir.resolve(className + ".class");
            Files.createDirectories(out.getParent());
            Files.write(out, bytes);
            logger.debug("Exported transformed class to " + out);
        } catch (IOException e) {
            logger.warn("Failed to export transformed class " + className, e);
        }
    }
}
