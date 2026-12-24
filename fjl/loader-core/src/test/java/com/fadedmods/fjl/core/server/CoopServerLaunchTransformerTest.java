package com.fadedmods.fjl.core.server;

import com.fadedmods.fjl.core.config.LoaderBootstrapConfig;
import com.fadedmods.fjl.core.log.FJLLoggerImpl;
import org.junit.jupiter.api.Test;
import org.junit.jupiter.api.io.TempDir;
import org.objectweb.asm.ClassReader;
import org.objectweb.asm.ClassWriter;
import org.objectweb.asm.MethodVisitor;
import org.objectweb.asm.Opcodes;
import org.objectweb.asm.tree.ClassNode;
import org.objectweb.asm.tree.MethodInsnNode;

import java.nio.file.Files;
import java.nio.file.Path;
import java.util.List;
import java.util.jar.Attributes;
import java.util.jar.JarOutputStream;
import java.util.jar.Manifest;

import static org.junit.jupiter.api.Assertions.*;

public class CoopServerLaunchTransformerTest {
    @TempDir Path temp;
    private static List<String> captured;

    @Test
    void instrumentedLauncherLinksHelperAndConfiguresCommandAtTheActualStartCall() throws Exception {
        var logger = FJLLoggerImpl.bootstrap(false);
        var transformer = new CoopServerLaunchTransformer(logger);
        Path agent = temp.resolve("FJL.jar");
        Manifest manifest = new Manifest();
        manifest.getMainAttributes().put(Attributes.Name.MANIFEST_VERSION, "1.0");
        manifest.getMainAttributes().putValue("Premain-Class", "com.fadedmods.fjl.agent.FJLAgent");
        try (var ignored = new JarOutputStream(Files.newOutputStream(agent), manifest)) {}
        CoopServerLaunch.configure(new LoaderBootstrapConfig(temp, temp, "default", null,
                false, false, false, List.of(), List.of()), agent, logger);

        byte[] transformed = transformer.apply(fixture("zombie.network.GameServer"));
        assertArrayEquals(transformed, transformer.apply(transformed));
        ClassNode node = new ClassNode();
        new ClassReader(transformed).accept(node, 0);
        int hooks = 0;
        for (var method : node.methods) for (var instruction : method.instructions) {
            if (!(instruction instanceof MethodInsnNode call)) continue;
            if (call.owner.equals(CoopServerLaunchTransformer.HELPER)) hooks++;
            // Replace only the OS process start with a recording sink, after applying production bytecode.
            // Thus the actual transformed method is verified and executed without starting the game.
            if (call.owner.equals("java/lang/ProcessBuilder") && call.name.equals("start")) {
                call.setOpcode(Opcodes.INVOKESTATIC);
                call.owner = "com/fadedmods/fjl/core/server/CoopServerLaunchTransformerTest";
                call.name = "capture";
                call.desc = "(Ljava/lang/ProcessBuilder;)Ljava/lang/Process;";
            }
        }
        assertEquals(1, hooks);
        ClassWriter writer = new ClassWriter(0);
        node.accept(writer);
        byte[] bytes = writer.toByteArray();
        Class<?> type = new ClassLoader(getClass().getClassLoader()) {
            Class<?> define() { return defineClass("zombie.network.CoopMaster", bytes, 0, bytes.length); }
        }.define();
        var launch = type.getDeclaredMethod("launchServer", String.class, String.class, int.class, boolean.class);
        launch.setAccessible(true);
        captured = null;
        launch.invoke(type.getConstructor().newInstance(), "test", "admin", 4, false);
        assertNotNull(captured);
        assertTrue(captured.contains("-javaagent:" + agent));
        assertTrue(captured.contains("-Dfjl.environment=SERVER"));
        assertTrue(captured.contains("-Dfjl.serverName=test"));
    }

    @Test
    void changedGameEntrypointIsRefusedAndUnrelatedClassesAreUntouched() {
        var transformer = new CoopServerLaunchTransformer(FJLLoggerImpl.bootstrap(false));
        assertThrows(IllegalStateException.class, () -> transformer.apply(fixture("other.Main")));
        assertNull(transformer.transform(null, "some/Other", null, null, fixture("other.Main")));
    }

    public static Process capture(ProcessBuilder builder) {
        captured = List.copyOf(builder.command());
        return null;
    }

    private static byte[] fixture(String main) {
        ClassWriter writer = new ClassWriter(ClassWriter.COMPUTE_FRAMES | ClassWriter.COMPUTE_MAXS);
        writer.visit(Opcodes.V25, Opcodes.ACC_PUBLIC, CoopServerLaunchTransformer.TARGET, null, "java/lang/Object", null);
        MethodVisitor init = writer.visitMethod(Opcodes.ACC_PUBLIC, "<init>", "()V", null, null);
        init.visitCode();
        init.visitVarInsn(Opcodes.ALOAD, 0);
        init.visitMethodInsn(Opcodes.INVOKESPECIAL, "java/lang/Object", "<init>", "()V", false);
        init.visitInsn(Opcodes.RETURN);
        init.visitMaxs(0, 0);
        init.visitEnd();
        MethodVisitor method = writer.visitMethod(Opcodes.ACC_PRIVATE, "launchServer",
                CoopServerLaunchTransformer.LAUNCH_DESCRIPTOR, null, new String[]{"java/io/IOException"});
        method.visitCode();
        method.visitTypeInsn(Opcodes.NEW, "java/lang/ProcessBuilder");
        method.visitInsn(Opcodes.DUP);
        method.visitIntInsn(Opcodes.BIPUSH, 5);
        method.visitTypeInsn(Opcodes.ANEWARRAY, "java/lang/String");
        String[] values = {"java", main, "-coop", "-servername", "test"};
        for (int i = 0; i < values.length; i++) {
            method.visitInsn(Opcodes.DUP);
            method.visitIntInsn(Opcodes.BIPUSH, i);
            method.visitLdcInsn(values[i]);
            method.visitInsn(Opcodes.AASTORE);
        }
        method.visitMethodInsn(Opcodes.INVOKESPECIAL, "java/lang/ProcessBuilder", "<init>", "([Ljava/lang/String;)V", false);
        method.visitMethodInsn(Opcodes.INVOKEVIRTUAL, "java/lang/ProcessBuilder", "start", "()Ljava/lang/Process;", false);
        method.visitInsn(Opcodes.POP);
        method.visitInsn(Opcodes.RETURN);
        method.visitMaxs(0, 0);
        method.visitEnd();
        writer.visitEnd();
        return writer.toByteArray();
    }
}
