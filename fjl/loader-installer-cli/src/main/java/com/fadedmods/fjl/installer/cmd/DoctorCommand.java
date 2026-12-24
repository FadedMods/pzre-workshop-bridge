package com.fadedmods.fjl.installer.cmd;

import com.fadedmods.fjl.api.LoaderConstants;
import com.fadedmods.fjl.core.util.HashUtil;
import com.google.gson.*;
import java.nio.file.*;
import java.util.*;
import java.util.regex.*;
import java.util.jar.JarFile;

/** On-demand, read-only diagnosis with a separate redacted support export. Never auto-deletes classes. */
public final class DoctorCommand {
    private static final Gson JSON=new GsonBuilder().setPrettyPrinting().create();
    private static final Pattern CLASS=Pattern.compile("(?:class: |class conflict[^:]*: |already loaded[^:]*: )([A-Za-z_$][\\w$]*(?:\\.[\\w$]+)+)",Pattern.CASE_INSENSITIVE);
    public CommandResult execute(Map<String,String> opts) throws Exception {
        Path home=DiagnosticsCommand.resolveZomboidHome(opts);
        Path game=StatusCommand.resolveGameDir(opts);
        Path file=home.resolve(LoaderConstants.LOADER_DIR_NAME).resolve("diagnostics/fjl-diagnostics.json");
        Map<String,Object> report=new LinkedHashMap<>();List<Map<String,Object>> findings=new ArrayList<>(),startup=new ArrayList<>();
        report.put("reportVersion",1);report.put("loaderToolVersion",LoaderConstants.VERSION);report.put("findings",findings);report.put("startupFiles",startup);
        report.put("gameRoot",game.toString());report.put("zomboidHome",home.toString());report.put("mutations",List.of());
        report.put("scope","Last-launch snapshot plus current files; this command cannot inspect classes in a running JVM");
        JsonObject snapshot=null;
        if(Files.isRegularFile(file)) {
            if(Files.size(file)>8*1024*1024) throw new IllegalArgumentException("Diagnostics exceeds 8 MiB");
            snapshot=JsonParser.parseString(Files.readString(file)).getAsJsonObject();
            report.put("snapshotModified",Files.getLastModifiedTime(file).toString());
            for(String key:List.of("loaderVersion","pzBuild","environment","agentActive","safeMode","dependencyGraph","multiplayer","failureCause","startupPayloadGuard"))
                if(snapshot.has(key)) report.put(key,snapshot.get(key));
            if(snapshot.has("startupPayloadGuard")) {
                JsonObject guard=snapshot.getAsJsonObject("startupPayloadGuard");
                if(guard.has("recoveryMessage") && !guard.get("recoveryMessage").isJsonNull())
                    findings.add(finding("startup-payload-guard",guard.get("recoveryMessage").getAsString(),
                            "Review startupPayloadGuard for the exact jar identity and preserved files; update PZ Optimized for this game build and restart"));
            }
        } else findings.add(finding("no-snapshot","No saved runtime diagnostics","Launch PZ with FJL once, then rerun doctor"));
        if(Files.isDirectory(game)) try(var files=Files.list(game)) {
            for(Path path:files.filter(Files::isRegularFile).sorted().toList()) {
                String name=path.getFileName().toString();
                if(!name.matches("(?i)(ProjectZomboid.*\\.json|.*\\.(bat|sh))") || Files.size(path)>262144) continue;
                String text=Files.readString(path);List<String> providers=new ArrayList<>();
                if(text.contains("FadedJavaLoader") || text.contains("FadedJavaLoader-Native")) providers.add("FJL");
                if(text.toLowerCase(Locale.ROOT).matches("(?s).*(zombiebuddy\\.jar|zbnative\\.(dll|so)).*")) providers.add("ZombieBuddy");
                if(!providers.isEmpty()) startup.add(Map.of("file",path.toString(),"providers",providers));
                if(providers.size()>1) findings.add(finding("multiple-providers","Both providers are referenced in "+path,"Choose one startup provider; FJL yields ZombieBuddy mods when the upstream agent is active"));
            }
        }
        List<Map<String,Object>> plugins=new ArrayList<>();report.put("plugins",plugins);
        if(snapshot!=null && snapshot.has("plugins")) for(JsonElement item:snapshot.getAsJsonArray("plugins")) {
            JsonObject plugin=item.getAsJsonObject();Map<String,Object> row=new LinkedHashMap<>();plugins.add(row);
            for(String key:List.of("id","version","state","enabled","sha256","jar","skipReason")) if(plugin.has(key)) row.put(key,plugin.get(key));
            String reason=plugin.has("skipReason") ? plugin.get("skipReason").getAsString() : "";
            if(!reason.isBlank()) {
                String remedy=reason.contains("already loaded") ? "Restart PZ after resolving the listed extra class/provider; loaded Java cannot be replaced safely"
                    : reason.toLowerCase(Locale.ROOT).contains("shadow") || reason.toLowerCase(Locale.ROOT).contains("collision") ? "Compare the listed origins; back up and remove only the confirmed stale extra copy, then restart"
                    : reason.contains("javaPreload") ? "Check the startup selection, preload setting and exact admitted JAR; then fully restart PZ"
                    : "Resolve the recorded refusal and its dependencies before loading the world; rerun preflight for this exact build and side";
                findings.add(finding("plugin-state",plugin.get("id").getAsString()+": "+reason,remedy));
                Matcher matcher=CLASS.matcher(reason);
                if(matcher.find()) row.put("classOrigins",classOrigins(game,matcher.group(1),plugin.has("jar") ? Path.of(plugin.get("jar").getAsString()) : null));
            }
        }
        report.put("repairPlan",findings.stream().map(f->f.get("suggestedAction")).distinct().toList());
        if(opts.containsKey("support-out")) {
            Path out=Path.of(opts.get("support-out")).toAbsolutePath().normalize();
            JsonElement redacted=redact(JSON.toJsonTree(report),List.of(game.toString(),home.toString(),System.getProperty("user.home")));
            Files.writeString(out,JSON.toJson(redacted),StandardOpenOption.CREATE_NEW);
            report.put("supportExport",out.toString());
        }
        return CommandResult.ok("doctor","Read-only report created; review findings and repair plan").detail("report",report);
    }
    private static Map<String,Object> finding(String code,String evidence,String action) {return Map.of("code",code,"evidence",evidence,"suggestedAction",action);}
    private static List<Map<String,Object>> classOrigins(Path game,String name,Path plugin) throws Exception {
        String resource=name.replace('.','/')+".class";List<Map<String,Object>> origins=new ArrayList<>();Set<Path> jars=new LinkedHashSet<>();
        if(plugin!=null && Files.isRegularFile(plugin)) jars.add(plugin);
        for(Path root:List.of(game,game.resolve("java"))) {
            Path loose=root.resolve(resource);if(Files.isRegularFile(loose)) origins.add(Map.of("origin",loose.toString(),"sha256",HashUtil.sha256(loose),"kind","loose-class"));
            if(Files.isDirectory(root)) try(var files=Files.list(root)) { files.filter(p->Files.isRegularFile(p) && p.toString().endsWith(".jar")).limit(512).forEach(jars::add); }
        }
        for(Path jar:jars) try(var archive=new JarFile(jar.toFile())) {
            var entry=archive.getJarEntry(resource);if(entry==null) continue;
            try(var input=archive.getInputStream(entry)) {
                byte[] bytes=input.readNBytes(16*1024*1024+1);if(bytes.length>16*1024*1024) throw new IllegalArgumentException("Oversized class");
                String hash=HexFormat.of().formatHex(java.security.MessageDigest.getInstance("SHA-256").digest(bytes));
                origins.add(Map.of("origin",jar+"!/"+resource,"sha256",hash,"kind",jar.equals(plugin) ? "selected-mod" : "classpath-candidate"));
            }
        } catch(java.io.IOException error) {origins.add(Map.of("origin",jar.toString(),"error","Cannot inspect JAR: "+error.getClass().getSimpleName()));}
        return origins;
    }
    static JsonElement redact(JsonElement value,List<String> roots) {
        if(value.isJsonObject()) {
            JsonObject out=new JsonObject();value.getAsJsonObject().entrySet().forEach(e->out.add(e.getKey(),e.getKey().matches("(?i).*(password|token|secret|authorization).*") ? new JsonPrimitive("<redacted>") : redact(e.getValue(),roots)));return out;
        }
        if(value.isJsonArray()) {JsonArray out=new JsonArray();value.getAsJsonArray().forEach(v->out.add(redact(v,roots)));return out;}
        if(!value.isJsonPrimitive() || !value.getAsJsonPrimitive().isString()) return value;
        String text=value.getAsString();
        for(String root:roots) if(root!=null && !root.isBlank()) {text=text.replace(root,"<local>").replace(root.replace('\\','/'),"<local>");}
        text=text.replaceAll("(?i)(password|token|secret|authorization)\\s*[:=]\\s*(?:\"[^\"]*\"|'[^']*'|\\S+)","$1=<redacted>")
            .replaceAll("(?i)(?:https?|s?ftp)://[^\\s]+","<url>")
            .replaceAll("(?i)[A-Z]:[\\\\/][^\\r\\n]*","<path>")
            .replaceAll("(?<![\\w<])/(?:home|Users|srv|server|gameserver|mnt|opt|tmp|var)/[^\\r\\n]*","<path>");
        return new JsonPrimitive(text);
    }
}
