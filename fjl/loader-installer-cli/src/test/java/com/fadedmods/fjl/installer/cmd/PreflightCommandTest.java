package com.fadedmods.fjl.installer.cmd;
import org.junit.jupiter.api.Test;
import org.junit.jupiter.api.io.TempDir;
import org.objectweb.asm.*;
import java.nio.file.*;
import java.util.*;
import java.util.jar.*;
import static org.junit.jupiter.api.Assertions.*;
class PreflightCommandTest {
    @TempDir Path root;
    Path plugin(String id,boolean badApi) throws Exception {
        return plugin(id, badApi, false);
    }
    Path plugin(String id, boolean badApi, boolean missingGameClass) throws Exception {
        Path mod=root.resolve(id);Files.createDirectories(mod);
        Files.writeString(mod.resolve("mod.info"),"id="+id+"\njavaPkgName=offline.fixture\njavaJarFile=plugin.jar\n");
        ClassWriter cw=new ClassWriter(0);cw.visit(Opcodes.V17,Opcodes.ACC_PUBLIC,"offline/fixture/Main",null,"java/lang/Object",null);
        var method=cw.visitMethod(Opcodes.ACC_STATIC,"<clinit>","()V",null,null);method.visitCode();
        method.visitLdcInsn("fjl.offline.mustNotExecute");method.visitLdcInsn("executed");method.visitMethodInsn(Opcodes.INVOKESTATIC,"java/lang/System","setProperty","(Ljava/lang/String;Ljava/lang/String;)Ljava/lang/String;",false);method.visitInsn(Opcodes.POP);
        if(badApi) method.visitMethodInsn(Opcodes.INVOKESTATIC,"me/zed_0xff/zombie_buddy/Exposer","notSupported","()V",false);
        if (missingGameClass) method.visitMethodInsn(Opcodes.INVOKESTATIC, "zombie/RemovedApi", "run", "()V", false);
        method.visitInsn(Opcodes.RETURN);method.visitMaxs(2,0);method.visitEnd();
        var main=cw.visitMethod(Opcodes.ACC_PUBLIC|Opcodes.ACC_STATIC,"main","([Ljava/lang/String;)V",null,null);main.visitCode();main.visitInsn(Opcodes.RETURN);main.visitMaxs(0,1);main.visitEnd();cw.visitEnd();
        try(var jar=new JarOutputStream(Files.newOutputStream(mod.resolve("plugin.jar")))) {jar.putNextEntry(new JarEntry("offline/fixture/Main.class"));jar.write(cw.toByteArray());jar.closeEntry();}
        return mod;
    }
    CommandResult inspect(String paths) throws Exception {return new PreflightCommand().execute(Map.of("plugins",paths,"game-dir",root.toString(),"build","42.20.4","side","CLIENT"));}
    @Test void admissionDoesNotInitializeModClassesAndSelectedDuplicatesFail() throws Exception {
        Path first=plugin("one",false),second=plugin("two",false);
        var admitted=inspect(first.toString());assertEquals(0,admitted.getCode(),admitted.getDetails().toString());assertNull(System.getProperty("fjl.offline.mustNotExecute"));
        var duplicate=inspect(first+";"+second);assertEquals(6,duplicate.getCode());assertTrue(duplicate.getDetails().get("conflicts").toString().contains("offline/fixture/Main.class"));
    }
    @Test void reportsUnsupportedApiAndPreloadCapabilityWithoutExecutingAnything() throws Exception {
        Path unsupported=plugin("unsupported",true);var result=inspect(unsupported.toString());assertEquals(6,result.getCode());assertTrue(result.getDetails().toString().contains("notSupported"));
        Path preload=plugin("preload",false);Files.writeString(preload.resolve("mod.info"),"javaPreload=true\n",StandardOpenOption.APPEND);
        result=inspect(preload.toString());assertEquals(0,result.getCode());assertTrue(result.getDetails().toString().contains("preload=true"));assertNull(System.getProperty("fjl.offline.mustNotExecute"));
    }

    @Test void unresolvedGameReferencesCanBeEnforcedByCi() throws Exception {
        Path mod = plugin("removed-versioned-api", false, true);
        var warning = inspect(mod.toString());
        assertEquals(0, warning.getCode(), warning.getDetails().toString());
        assertTrue(warning.getDetails().toString().contains("missing class zombie/RemovedApi"));
        var strict = new PreflightCommand().execute(Map.of("plugins", mod.toString(), "game-dir", root.toString(),
                "build", "42.20.4", "side", "CLIENT", "strict-linkage", "true"));
        assertEquals(6, strict.getCode(), strict.getDetails().toString());
        assertNull(System.getProperty("fjl.offline.mustNotExecute"));
    }
}
