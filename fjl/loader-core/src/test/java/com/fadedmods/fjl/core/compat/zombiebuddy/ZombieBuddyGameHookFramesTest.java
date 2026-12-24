package com.fadedmods.fjl.core.compat.zombiebuddy;

import com.fadedmods.fjl.core.log.FJLLoggerImpl;
import org.junit.jupiter.api.Test;
import org.objectweb.asm.*;

import java.lang.reflect.Method;
import java.util.Map;

import static org.junit.jupiter.api.Assertions.*;

class ZombieBuddyGameHookFramesTest {
    @Test void resolvedPathHookVerifiesWithChangedLocalsAndOriginalBranchFrames() throws Exception {
        for (boolean existingResumeFrame : new boolean[]{false, true}) verifyFixture(existingResumeFrame);
    }

    private void verifyFixture(boolean existingResumeFrame) throws Exception {
        byte[] transformed = new ZombieBuddyGameHooks(FJLLoggerImpl.bootstrap(false)).transform(null,
                ZombieBuddyGameHooks.LUA_MANAGER, null, null, luaManager(existingResumeFrame));
        assertNotNull(transformed);
        assertTrue(transformed.length > 8, "The hook must retain a valid class");
        Map<String, byte[]> fixtures = Map.of(ZombieBuddyGameHooks.LUA_MANAGER.replace('/', '.'), transformed,
                ZombieBuddyGameHooks.FILE_SYSTEM.replace('/', '.'), filesystem());
        ClassLoader isolated = new ClassLoader(getClass().getClassLoader()) {
            @Override protected Class<?> loadClass(String name, boolean resolve) throws ClassNotFoundException {
                synchronized (getClassLoadingLock(name)) {
                    byte[] bytes = fixtures.get(name);
                    if (bytes == null) return super.loadClass(name, resolve);
                    Class<?> type = findLoadedClass(name);
                    if (type == null) type = defineClass(name, bytes, 0, bytes.length);
                    if (resolve) resolveClass(type);
                    return type;
                }
            }
        };
        Method run = isolated.loadClass(ZombieBuddyGameHooks.LUA_MANAGER.replace('/', '.'))
                .getMethod("RunLuaInternal", String.class, boolean.class);
        // Reflective invocation makes the JVM verify the generated stack maps, rather
        // than merely parsing the output with ASM.
        assertEquals("fjl-frame-fixture.lua", run.invoke(null, "fjl-frame-fixture.lua", false));
        assertEquals("fjl-frame-fixture.lua", run.invoke(null, "fjl-frame-fixture.lua", true));
    }

    private static byte[] luaManager(boolean existingResumeFrame) {
        ClassWriter writer = new ClassWriter(ClassWriter.COMPUTE_FRAMES);
        writer.visit(Opcodes.V25, Opcodes.ACC_PUBLIC, ZombieBuddyGameHooks.LUA_MANAGER, null, "java/lang/Object", null);
        MethodVisitor method = writer.visitMethod(Opcodes.ACC_PUBLIC | Opcodes.ACC_STATIC, "RunLuaInternal",
                "(Ljava/lang/String;Z)Ljava/lang/Object;", null, null);
        method.visitCode();
        method.visitInsn(Opcodes.LCONST_1); method.visitVarInsn(Opcodes.LSTORE, 2);
        method.visitLdcInsn("extra"); method.visitVarInsn(Opcodes.ASTORE, 4);
        Label branch = new Label();
        method.visitVarInsn(Opcodes.ILOAD, 1); method.visitJumpInsn(Opcodes.IFEQ, branch);
        method.visitLdcInsn("other"); method.visitVarInsn(Opcodes.ASTORE, 4);
        method.visitLabel(branch);
        Label resolve = new Label(), resume = new Label();
        if (existingResumeFrame) {
            method.visitVarInsn(Opcodes.ILOAD, 1); method.visitJumpInsn(Opcodes.IFEQ, resolve);
            method.visitVarInsn(Opcodes.ALOAD, 0); method.visitJumpInsn(Opcodes.GOTO, resume);
            method.visitLabel(resolve);
        }
        method.visitVarInsn(Opcodes.ALOAD, 0);
        method.visitMethodInsn(Opcodes.INVOKESTATIC, ZombieBuddyGameHooks.FILE_SYSTEM,
                "getString", "(Ljava/lang/String;)Ljava/lang/String;", false);
        if (existingResumeFrame) method.visitLabel(resume);
        method.visitVarInsn(Opcodes.ASTORE, 5);
        method.visitVarInsn(Opcodes.LLOAD, 2); method.visitInsn(Opcodes.POP2);
        method.visitVarInsn(Opcodes.ALOAD, 4);
        method.visitMethodInsn(Opcodes.INVOKEVIRTUAL, "java/lang/String", "length", "()I", false);
        method.visitInsn(Opcodes.POP);
        method.visitVarInsn(Opcodes.ALOAD, 5); method.visitInsn(Opcodes.ARETURN);
        method.visitMaxs(0, 0); method.visitEnd(); writer.visitEnd();
        return writer.toByteArray();
    }

    private static byte[] filesystem() {
        ClassWriter writer = new ClassWriter(ClassWriter.COMPUTE_MAXS);
        writer.visit(Opcodes.V25, Opcodes.ACC_PUBLIC, ZombieBuddyGameHooks.FILE_SYSTEM, null, "java/lang/Object", null);
        MethodVisitor method = writer.visitMethod(Opcodes.ACC_PUBLIC | Opcodes.ACC_STATIC, "getString",
                "(Ljava/lang/String;)Ljava/lang/String;", null, null);
        method.visitCode(); method.visitVarInsn(Opcodes.ALOAD, 0); method.visitInsn(Opcodes.ARETURN);
        method.visitMaxs(0, 0); method.visitEnd(); writer.visitEnd();
        return writer.toByteArray();
    }
}
