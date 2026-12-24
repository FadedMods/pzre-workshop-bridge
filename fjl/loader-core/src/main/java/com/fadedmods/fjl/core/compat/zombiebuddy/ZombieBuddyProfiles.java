package com.fadedmods.fjl.core.compat.zombiebuddy;

import com.fadedmods.fjl.core.discovery.DiscoveredPlugin;
import org.objectweb.asm.ClassReader;
import org.objectweb.asm.Opcodes;
import org.objectweb.asm.tree.*;

import java.io.IOException;
import java.security.MessageDigest;
import java.security.NoSuchAlgorithmException;
import java.util.HexFormat;
import java.util.List;
import java.util.Map;
import java.util.Set;

/** Narrow, audited compatibility exceptions. Unknown versions keep ordinary admission checks. */
final class ZombieBuddyProfiles {
    private static final String PROBE = "com/pavelvoronin/pz3d/ChunkProbe";
    private static final Set<String> PROBE_HASHES = Set.of(
            "c3ed27275125b9207a62413d645e261e083d6245b9a3e3448b44dd39b1083414",
            "4eea49596f7d372632dd2f2c681c23e91595f8ec2f5f06ce91cfcda416851012");
    static final String OPTIONAL_PROBE_NOTE = "Optional PZ3D chunk timing probes omitted by FJL; "
            + "mod startup continues without these timing diagnostics";
    static final String DISABLED_DISTANCE_NOTE = "ATOMIC's disabled chunk render-distance patch remains disabled";
    static final String HOP_BITS_NOTE = "Adapted audited HopOverIt pathfinding advice to 64-bit game flags; upper bits preserved";
    private static final String HOP_ADVICE = "com/hopoverit/HOI_Patch_Rerouting";
    private static final String HOP_TARGET = "zombie/pathfind/nativeCode/SquareUpdateTask";
    private static final String HOP_PARAMETER = "Lzombie/iso/IsoGridSquare;";
    static final String VIEWPOINT_JAR_NOTE = "Viewpoint's build check verifies the staged stock "
            + "game JAR (fjl.game.root) instead of the bridge JAR that serves game classes";
    private static final String VIEWPOINT_BUILD_PIN = "viewpoint/platform/BuildPin";
    private static final String VIEWPOINT_BUILD_PIN_HASH =
            "da7153c1238b085cdab418cf59d96fed974f5f59ee5f9825cd6253ba237be247";
    private ZombieBuddyProfiles() {}

    static String adapt(DiscoveredPlugin plugin, byte[] original, ClassNode type, List<String> notes,
                        ClassLoader resources) throws IOException {
        if (VIEWPOINT_BUILD_PIN.equals(type.name) && "Viewpoint".equals(plugin.getZombieBuddyMetadata().modId())
                && "viewpoint".equals(plugin.getZombieBuddyMetadata().packageName())
                && VIEWPOINT_BUILD_PIN_HASH.equals(sha256(original))) {
            redirectGameJar(type);
            notes.add(VIEWPOINT_JAR_NOTE);
            return "viewpoint-game-jar-v1";
        }
        if (HOP_ADVICE.equals(type.name) && "HopOverIt".equals(plugin.getZombieBuddyMetadata().modId())
                && "com.hopoverit".equals(plugin.getZombieBuddyMetadata().packageName())
                && "e26a9d500c3311bdae86b68e47ea2493c2f55748da9bb4d3f80112ca0a5f57e4".equals(sha256(original))
                && hopTargetReturnsLong(resources)) {
            widenHopPathBits(type);
            notes.add(HOP_BITS_NOTE);
            return "hopoverit-path-bits64-v1";
        }
        if ("PZ3DTextureChanger".equals(plugin.getZombieBuddyMetadata().modId())
                && "com.pavelvoronin.pz3d".equals(plugin.getZombieBuddyMetadata().packageName())
                && "com/pavelvoronin/pz3d/ZBF_Patch_IsoChunkMap".equals(type.name)
                && "2766be3e8c7742c5afba2ea3e6c2bb1ec4fe79f6db4f951bd063551dfcf09709".equals(sha256(original))
                && ZombieBuddyJar.annotation(type.visibleAnnotations,
                        "Lcom/pavelvoronin/pz3d/ZBF_DisabledPatch;") != null) {
            // The author replaced its class @Patch with a disabled marker but retained method
            // advice annotations. Keep the helper code/disabled marker and never register it.
            for (MethodNode method : type.methods) if (method.visibleAnnotations != null)
                method.visibleAnnotations.removeIf(annotation -> annotation.desc.equals(ZombieBuddyJar.PATCH + "$OnEnter;")
                        || annotation.desc.equals(ZombieBuddyJar.PATCH + "$OnExit;"));
            notes.add(DISABLED_DISTANCE_NOTE);
        }
        if (!PROBE.equals(type.name) || !"com.pavelvoronin.pz3d".equals(plugin.getZombieBuddyMetadata().packageName())
                || !Set.of("pz3d", "PZ3DTextureChanger").contains(plugin.getZombieBuddyMetadata().modId())) return null;
        if (!PROBE_HASHES.contains(sha256(original))) return null;
        MethodNode install = type.methods.stream().filter(method -> method.name.equals("install")
                && method.desc.equals("()V") && (method.access & Opcodes.ACC_STATIC) != 0).findFirst()
                .orElseThrow(() -> new IOException("Audited PZ3D probe has no install method"));
        // This exact probe only times existing host operations. Its own upstream failure path is
        // optional, but linkage errors for Loader escape its catch(Exception). Remove that path
        // without making Loader or a JVM Instrumentation handle available to third-party code.
        install.instructions.clear();
        install.tryCatchBlocks.clear();
        install.localVariables = null;
        install.visibleLocalVariableAnnotations = null;
        install.invisibleLocalVariableAnnotations = null;
        install.instructions.add(new FieldInsnNode(Opcodes.GETSTATIC, "java/lang/System", "out", "Ljava/io/PrintStream;"));
        install.instructions.add(new LdcInsnNode("[FJL/ZB] " + OPTIONAL_PROBE_NOTE));
        install.instructions.add(new MethodInsnNode(Opcodes.INVOKEVIRTUAL, "java/io/PrintStream", "println", "(Ljava/lang/String;)V", false));
        install.instructions.add(new InsnNode(Opcodes.RETURN));
        install.maxStack = 2;
        install.maxLocals = 0;
        notes.add(OPTIONAL_PROBE_NOTE);
        return "pz3d-optional-chunk-timing-v1";
    }

    /** The mod locates the game JAR through Core's code source; the bridge serves
     *  game classes from its own JAR, so point the lookup at the staged stock JAR
     *  the bridge validated for this fork. The mod's own SHA-256 check still runs
     *  against that real game artifact. */
    private static void redirectGameJar(ClassNode type) throws IOException {
        MethodNode gameJar = type.methods.stream().filter(method -> method.name.equals("gameJar")
                && method.desc.equals("()Ljava/io/File;") && (method.access & Opcodes.ACC_STATIC) != 0)
                .findFirst().orElseThrow(() -> new IOException("Audited Viewpoint build gate signature changed"));
        LabelNode original = new LabelNode(), drop = new LabelNode();
        InsnList pre = new InsnList();
        pre.add(new LdcInsnNode("fjl.game.root"));
        pre.add(new MethodInsnNode(Opcodes.INVOKESTATIC, "java/lang/System", "getProperty",
                "(Ljava/lang/String;)Ljava/lang/String;", false));
        pre.add(new VarInsnNode(Opcodes.ASTORE, 0));
        pre.add(new VarInsnNode(Opcodes.ALOAD, 0));
        pre.add(new JumpInsnNode(Opcodes.IFNULL, original));
        pre.add(new TypeInsnNode(Opcodes.NEW, "java/io/File"));
        pre.add(new InsnNode(Opcodes.DUP));
        pre.add(new VarInsnNode(Opcodes.ALOAD, 0));
        pre.add(new LdcInsnNode("projectzomboid.jar"));
        pre.add(new MethodInsnNode(Opcodes.INVOKESPECIAL, "java/io/File", "<init>",
                "(Ljava/lang/String;Ljava/lang/String;)V", false));
        pre.add(new InsnNode(Opcodes.DUP));
        pre.add(new MethodInsnNode(Opcodes.INVOKEVIRTUAL, "java/io/File", "isFile", "()Z", false));
        pre.add(new JumpInsnNode(Opcodes.IFEQ, drop));
        pre.add(new InsnNode(Opcodes.ARETURN));
        pre.add(drop);
        pre.add(new FrameNode(Opcodes.F_SAME1, 0, null, 1, new Object[]{"java/io/File"}));
        pre.add(new InsnNode(Opcodes.POP));
        pre.add(original);
        pre.add(new FrameNode(Opcodes.F_SAME, 0, null, 0, null));
        gameJar.instructions.insert(pre);
        gameJar.maxStack = Math.max(gameJar.maxStack, 4);
        gameJar.maxLocals = Math.max(gameJar.maxLocals, 1);
    }

    private static boolean hopTargetReturnsLong(ClassLoader resources) throws IOException {
        try (var input = resources.getResourceAsStream(HOP_TARGET + ".class")) {
            if (input == null) return false;
            ClassNode target = new ClassNode();
            new ClassReader(input).accept(target, ClassReader.SKIP_CODE | ClassReader.SKIP_DEBUG | ClassReader.SKIP_FRAMES);
            // Do not reinterpret path flags on a future game which changes their meaning.
            for (var flag : Map.of("BIT_SOLID", 1L, "BIT_SOLID_TRANS", 1024L, "BIT_CAN_PATH_W", 8192L,
                    "BIT_CAN_PATH_N", 16384L, "BIT_THUMPABLE", 131072L).entrySet()) {
                if (target.fields.stream().noneMatch(field -> field.name.equals(flag.getKey())
                        && field.desc.equals("J") && flag.getValue().equals(field.value))) return false;
            }
            return target.methods.stream().anyMatch(method -> method.name.equals("getBits")
                    && method.desc.equals("(" + HOP_PARAMETER + ")J") && (method.access & Opcodes.ACC_STATIC) != 0);
        }
    }

    /** The fingerprinted author's method only changes these low masks. Keep all other 64 bits. */
    private static void widenHopPathBits(ClassNode type) throws IOException {
        MethodNode exit = type.methods.stream().filter(method -> method.name.equals("exit")
                && method.desc.equals("(" + HOP_PARAMETER + "I)V") && (method.access & Opcodes.ACC_STATIC) != 0)
                .findFirst().orElseThrow(() -> new IOException("Audited HopOverIt advice signature changed"));
        exit.desc = "(" + HOP_PARAMETER + "J)V";
        exit.instructions.clear();
        exit.tryCatchBlocks.clear();
        exit.localVariables = null;
        exit.visibleLocalVariableAnnotations = null;
        exit.invisibleLocalVariableAnnotations = null;
        LabelNode enabled = new LabelNode(), done = new LabelNode();
        InsnList code = exit.instructions;
        code.add(new InsnNode(Opcodes.ICONST_1));
        code.add(new FieldInsnNode(Opcodes.PUTSTATIC, HOP_ADVICE, "adviceRan", "Z"));
        code.add(new FieldInsnNode(Opcodes.GETSTATIC, HOP_ADVICE, "enabled", "Z"));
        code.add(new JumpInsnNode(Opcodes.IFNE, enabled));
        code.add(new InsnNode(Opcodes.RETURN));
        code.add(enabled);
        code.add(new FrameNode(Opcodes.F_SAME, 0, null, 0, null));
        code.add(new VarInsnNode(Opcodes.LLOAD, 1));
        code.add(new LdcInsnNode(1025L));
        code.add(new InsnNode(Opcodes.LAND));
        code.add(new LdcInsnNode(1024L));
        code.add(new InsnNode(Opcodes.LCMP));
        code.add(new JumpInsnNode(Opcodes.IFNE, done));
        for (long flag : new long[]{8192L, 16384L, 131072L}) {
            code.add(new VarInsnNode(Opcodes.LLOAD, 1));
            code.add(new LdcInsnNode(flag));
            code.add(new InsnNode(Opcodes.LOR));
            code.add(new VarInsnNode(Opcodes.LSTORE, 1));
        }
        code.add(new VarInsnNode(Opcodes.LLOAD, 1));
        code.add(new LdcInsnNode(-1025L));
        code.add(new InsnNode(Opcodes.LAND));
        code.add(new VarInsnNode(Opcodes.LSTORE, 1));
        code.add(done);
        code.add(new FrameNode(Opcodes.F_SAME, 0, null, 0, null));
        code.add(new InsnNode(Opcodes.RETURN));
        exit.maxStack = 4;
        exit.maxLocals = 3;
    }

    /** PNGframe's audited Viewpoint integration is an optional companion to its vanilla patches. */

    // EFZ 1.2.5.2 ships an isometric path and separate Viewpoint integrations.
    // The client mod.info requires Gunworks and ZombieBuddy. The binary identity
    // pins both the optional integration list and the single receiver-only hook.
    private static boolean efzClient(DiscoveredPlugin plugin) {
        return plugin != null && plugin.isZombieBuddy()
                && "EscapeFromZomboidFirearms".equals(plugin.getZombieBuddyMetadata().modId())
                && "pz.escapefromzomboidfirearms.zb".equals(plugin.getZombieBuddyMetadata().packageName())
                && "7a5e15ce33bd7945aeb39f3eebcacfe45e97558e73b4aab63bf7d4c07d246bc2".equals(plugin.getSha256());
    }

    static void applyEfzClient(DiscoveredPlugin plugin, ZombieBuddyJar jar) {
        if (!efzClient(plugin)) return;
        // @This binds the receiver, not a zero-argument load overload. Constrain
        // this advice to B42's exact InventoryItem.load(ByteBuffer,int) parameters.
        for (int i = 0; i < jar.patches.size(); i++) {
            var patch = jar.patches.get(i);
            if (patch.adviceClass().equals("pz.escapefromzomboidfirearms.zb.PatchAmmoKind$Load")
                    && patch.targetClass().equals("zombie.inventory.InventoryItem")
                    && patch.methodName().equals("load") && patch.strict() && !patch.delegation()
                    && patch.signatures().size() == 1 && patch.signatures().get(0).empty()) {
                var args = List.of(new ZombieBuddyJar.Binding(0, "Ljava/nio/ByteBuffer;", false),
                        new ZombieBuddyJar.Binding(1, "I", false));
                var signature = new ZombieBuddyJar.Signature(args, true, false, false);
                jar.patches.set(i, new ZombieBuddyJar.PatchSpec(patch.adviceClass(), patch.targetClass(),
                        patch.methodName(), true, false, List.of(signature)));
                jar.compatibilityNotes.add("EFZ 1.2.5.2 InventoryItem.load(ByteBuffer,int) receiver binding");
            }
        }
    }

    static boolean isOptionalPatch(DiscoveredPlugin plugin, ZombieBuddyJar.PatchSpec patch) {
        // Admission calls this only for an absent external owner. Installed
        // Viewpoint classes still require their real owner and patch validation.
        if (efzClient(plugin) && patch.targetClass().startsWith("viewpoint.")
                && patch.adviceClass().startsWith("pz.escapefromzomboidfirearms.zb.")) return true;

        return plugin != null && plugin.isZombieBuddy()
                && "PNGframe".equals(plugin.getZombieBuddyMetadata().modId())
                && "1e66bd7e68386ebe573a832734fe01320ad9cb26f2baf9019893670d6c70902c".equals(plugin.getSha256())
                && patch.adviceClass().equals("com.dududu.PNGframe.ModelPass_prepare_P")
                && patch.targetClass().equals("viewpoint.render.ModelPass") && patch.methodName().equals("prepare");
    }

    private static String sha256(byte[] bytes) {
        try { return HexFormat.of().formatHex(MessageDigest.getInstance("SHA-256").digest(bytes)); }
        catch (NoSuchAlgorithmException impossible) { throw new IllegalStateException(impossible); }
    }
}
