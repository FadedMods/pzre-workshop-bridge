package com.fadedmods.fjl.transform.compat;

import com.fadedmods.fjl.api.FJLGameBuild;
import com.fadedmods.fjl.api.FJLLogger;
import org.objectweb.asm.ClassReader;
import org.objectweb.asm.Opcodes;
import org.objectweb.asm.tree.AbstractInsnNode;
import org.objectweb.asm.tree.ClassNode;
import org.objectweb.asm.tree.FieldInsnNode;
import org.objectweb.asm.tree.IntInsnNode;
import org.objectweb.asm.tree.InvokeDynamicInsnNode;
import org.objectweb.asm.tree.LdcInsnNode;
import org.objectweb.asm.tree.MethodInsnNode;
import org.objectweb.asm.tree.TypeInsnNode;

import java.io.IOException;
import java.nio.file.Path;
import java.util.Optional;
import java.util.jar.JarFile;
import java.util.regex.Pattern;

/** Reads the constants used by the shipped Core class without defining or initializing it. */
public final class GameBuildReader {
    private static final String CORE = "zombie/core/Core";
    private static final String VERSION = "zombie/core/GameVersion";
    private static final Pattern LEGACY_PATCH = Pattern.compile("\\x01\\.([0-9]{1,3})");

    private GameBuildReader() {}

    /** Best-effort identity for offline reports that can still compare an unfamiliar JAR. */
    public static Optional<FJLGameBuild> readForReport(Path gameJar, FJLLogger logger) {
        if (gameJar == null) {
            return Optional.empty();
        }
        try {
            return read(gameJar);
        } catch (IOException failure) {
            logger.warn("Could not identify the build in " + gameJar, failure);
            return Optional.empty();
        }
    }

    /** Empty if the archive has no Core class. An unrecognized Core class is an inspection failure. */
    public static Optional<FJLGameBuild> read(Path gameJar) throws IOException {
        try (JarFile jar = new JarFile(gameJar.toFile(), false)) {
            var entry = jar.getJarEntry(CORE + ".class");
            if (entry == null) {
                return Optional.empty();
            }
            ClassNode core = new ClassNode();
            try (var input = jar.getInputStream(entry)) {
                new ClassReader(input).accept(core, ClassReader.SKIP_DEBUG | ClassReader.SKIP_FRAMES);
            }
            return Optional.of(readCore(core));
        } catch (RuntimeException failure) {
            throw new IOException("Cannot read Project Zomboid build from " + gameJar, failure);
        }
    }

    private static FJLGameBuild readCore(ClassNode core) throws IOException {
        var initializer = core.methods.stream().filter(method -> method.name.equals("<clinit>"))
                .findFirst().orElseThrow(() -> new IOException("Missing Core static initializer"));
        String version = null;
        String revision = null;
        for (AbstractInsnNode instruction : initializer.instructions) {
            if (!(instruction instanceof FieldInsnNode field) || field.getOpcode() != Opcodes.PUTSTATIC
                    || !field.owner.equals(CORE)) {
                continue;
            }
            AbstractInsnNode value = previousInstruction(field);
            if (field.name.equals("gameVersion") && field.desc.equals("L" + VERSION + ";")) {
                version = readVersion(core, value);
            } else if (field.name.equals("gitRevision") && value instanceof LdcInsnNode literal
                    && literal.cst instanceof String text && text.matches("[a-fA-F0-9]{7,64}")) {
                revision = text;
            }
        }
        if (version == null || revision == null) {
            throw new IOException("Unrecognized Core gameVersion or gitRevision");
        }
        FJLGameBuild build = FJLGameBuild.parse(version + " " + revision);
        if (build.equals(FJLGameBuild.unknown())) {
            throw new IOException("Invalid Core version " + version);
        }
        return build;
    }

    private static String readVersion(ClassNode core, AbstractInsnNode value) throws IOException {
        if (!(value instanceof MethodInsnNode call) || call.getOpcode() != Opcodes.INVOKESPECIAL
                || !call.owner.equals(VERSION) || !call.name.equals("<init>")) {
            return null;
        }
        AbstractInsnNode suffixNode = previousInstruction(call);
        if (!(suffixNode instanceof LdcInsnNode literal) || !(literal.cst instanceof String suffix)) {
            return null;
        }
        AbstractInsnNode minor = previousInstruction(suffixNode);
        int patch;
        if (call.desc.equals("(IIILjava/lang/String;)V")) {
            patch = integer(minor);
            minor = previousInstruction(minor);
        } else if (call.desc.equals("(IILjava/lang/String;)V")) {
            patch = legacyPatch(core);
        } else {
            return null;
        }
        AbstractInsnNode major = previousInstruction(minor);
        AbstractInsnNode duplicate = previousInstruction(major);
        if (duplicate == null || duplicate.getOpcode() != Opcodes.DUP
                || !(previousInstruction(duplicate) instanceof TypeInsnNode allocation)
                || allocation.getOpcode() != Opcodes.NEW || !allocation.desc.equals(VERSION)) {
            return null;
        }
        return integer(major) + "." + integer(minor) + "." + patch + suffix;
    }

    private static int legacyPatch(ClassNode core) throws IOException {
        var accessor = core.methods.stream()
                .filter(method -> method.name.equals("getGameAndBuildVersion") && method.desc.equals("()Ljava/lang/String;"))
                .findFirst().orElseThrow(() -> new IOException("Missing Core legacy patch accessor"));
        for (AbstractInsnNode instruction : accessor.instructions) {
            if (instruction instanceof InvokeDynamicInsnNode concat
                    && concat.bsm.getOwner().equals("java/lang/invoke/StringConcatFactory")
                    && concat.bsm.getName().equals("makeConcatWithConstants")
                    && concat.bsmArgs.length == 1 && concat.bsmArgs[0] instanceof String recipe) {
                var match = LEGACY_PATCH.matcher(recipe);
                if (match.matches()) {
                    return Integer.parseInt(match.group(1));
                }
            }
        }
        throw new IOException("Unrecognized Core legacy patch bytecode");
    }

    private static AbstractInsnNode previousInstruction(AbstractInsnNode instruction) {
        AbstractInsnNode previous = instruction == null ? null : instruction.getPrevious();
        while (previous != null && previous.getOpcode() < 0) {
            previous = previous.getPrevious();
        }
        return previous;
    }

    private static int integer(AbstractInsnNode instruction) throws IOException {
        if (instruction != null && instruction.getOpcode() >= Opcodes.ICONST_0
                && instruction.getOpcode() <= Opcodes.ICONST_5) {
            return instruction.getOpcode() - Opcodes.ICONST_0;
        }
        if (instruction instanceof IntInsnNode literal
                && (literal.getOpcode() == Opcodes.BIPUSH || literal.getOpcode() == Opcodes.SIPUSH)) {
            return literal.operand;
        }
        if (instruction instanceof LdcInsnNode literal && literal.cst instanceof Integer value) {
            return value;
        }
        throw new IOException("Expected constant in Core gameVersion");
    }
}
