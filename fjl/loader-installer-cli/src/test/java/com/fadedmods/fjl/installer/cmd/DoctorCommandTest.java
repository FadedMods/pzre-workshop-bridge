package com.fadedmods.fjl.installer.cmd;
import com.google.gson.*;
import org.junit.jupiter.api.Test;
import org.junit.jupiter.api.io.TempDir;
import java.nio.file.*;
import java.util.*;
import java.util.jar.*;
import static org.junit.jupiter.api.Assertions.*;
class DoctorCommandTest {
    @TempDir Path root;
    @Test void identifiesClasspathOriginAndExportsRedactedReportWithoutChangingFiles() throws Exception {
        Path game=root.resolve("game"), home=root.resolve("private-home"),diag=home.resolve("FadedJavaLoader/diagnostics/fjl-diagnostics.json");
        Files.createDirectories(game.resolve("com/csi"));Files.createDirectories(diag.getParent());
        Files.write(game.resolve("com/csi/AimingReticlePatch.class"),new byte[]{1,2,3});
        Path mod=root.resolve("selected.jar");try(var jar=new JarOutputStream(Files.newOutputStream(mod))) {jar.putNextEntry(new JarEntry("com/csi/AimingReticlePatch.class"));jar.write(new byte[]{1,2,3});jar.closeEntry();}
        JsonObject plugin=new JsonObject();plugin.addProperty("id","zb.com.csi");plugin.addProperty("jar",mod.toString());plugin.addProperty("state","FAILED");
        plugin.addProperty("skipReason","Compatibility mod would shadow an existing game/loader class: com.csi.AimingReticlePatch password=private-value");
        JsonObject snapshot=new JsonObject();JsonArray plugins=new JsonArray();plugins.add(plugin);snapshot.add("plugins",plugins);snapshot.addProperty("secret","not-for-export");
        JsonObject guard=new JsonObject();guard.addProperty("recoveryMessage","Incompatible PZ Optimized classes bypassed; update PZ Optimized");
        guard.addProperty("bypassedClassCount",3);snapshot.add("startupPayloadGuard",guard);
        Files.writeString(diag,snapshot.toString());byte[] before=Files.readAllBytes(diag);Path out=root.resolve("support.json");
        var result=new DoctorCommand().execute(Map.of("game-dir",game.toString(),"zomboid-home",home.toString(),"support-out",out.toString()));
        String report=new Gson().toJson(result.getDetails());assertTrue(report.contains("classOrigins"));assertTrue(report.contains("selected-mod"));assertTrue(report.contains("loose-class"));
        assertTrue(report.contains("startupPayloadGuard"));assertTrue(report.contains("Incompatible PZ Optimized classes bypassed"));
        String exported=Files.readString(out);assertFalse(exported.contains("private-value"));assertFalse(exported.contains("private-home"));assertFalse(exported.contains(root.toString()));assertFalse(exported.contains("not-for-export"));
        assertArrayEquals(before,Files.readAllBytes(diag));assertTrue(Files.exists(game.resolve("com/csi/AimingReticlePatch.class")));
        assertThrows(FileAlreadyExistsException.class,()->new DoctorCommand().execute(Map.of("game-dir",game.toString(),"zomboid-home",home.toString(),"support-out",out.toString())));
    }
}
