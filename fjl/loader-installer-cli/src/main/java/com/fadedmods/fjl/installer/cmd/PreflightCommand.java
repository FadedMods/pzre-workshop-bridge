package com.fadedmods.fjl.installer.cmd;

import com.fadedmods.fjl.api.*;
import com.fadedmods.fjl.core.compat.zombiebuddy.*;
import com.fadedmods.fjl.core.discovery.DiscoveredPlugin;
import com.fadedmods.fjl.core.enabled.ModIdAliases;
import com.fadedmods.fjl.core.manifest.PluginManifestParser;
import com.fadedmods.fjl.core.scan.ProtectedPackageScanner;
import com.fadedmods.fjl.core.tools.GameLinkageAudit;
import com.fadedmods.fjl.core.util.HashUtil;
import com.fadedmods.fjl.installer.InstallerStderrLogger;
import com.fadedmods.fjl.installer.install.PzInstallDetector;
import com.fadedmods.fjl.mixin.FJLMixinBootstrap;
import com.fadedmods.fjl.core.config.LoaderBootstrapConfig;
import com.fadedmods.fjl.transform.InstalledClassOverrideStage;
import com.fadedmods.fjl.transform.StartupPayloadPolicy;
import com.fadedmods.fjl.transform.compat.GameBuildReader;
import com.fadedmods.fjl.transform.compat.GameCompatibilityPlan;
import com.fadedmods.fjl.transform.compat.LegacyGameCalls;
import java.io.ByteArrayInputStream;
import java.net.*;
import java.nio.file.*;
import java.util.*;
import java.util.jar.JarFile;

/** Explicit offline command. A pass is bytecode admission, not an in-game compatibility certificate. */
public final class PreflightCommand {
    public CommandResult execute(Map<String,String> opts) throws Exception {
        if (!opts.containsKey("plugins") || !opts.containsKey("game-dir") || !opts.containsKey("side"))
            return CommandResult.fail(2,"preflight","Required: --plugins <JAR/mod-directory;...> --game-dir <path> --side CLIENT|SERVER");
        var detection = new PzInstallDetector().detect(Path.of(opts.get("game-dir")));
        Path game = detection.root();
        if (!Files.isDirectory(game)) throw new IllegalArgumentException("Game directory does not exist");
        Path gameJar = detection.projectZomboidJar();
        FJLLogger quiet = new InstallerStderrLogger().getChild("preflight");
        Optional<FJLGameBuild> artifactBuild = GameBuildReader.readForReport(gameJar, quiet);
        FJLGameBuild build = opts.containsKey("build") ? FJLGameBuild.parse(opts.get("build"))
                : artifactBuild.orElseThrow(() -> new IllegalArgumentException("Cannot detect build. Supply --build for a fixture without Core."));
        if (build.equals(FJLGameBuild.unknown())) throw new IllegalArgumentException("Invalid Project Zomboid build");
        FJLEnvironment side=FJLEnvironment.valueOf(opts.get("side").toUpperCase(Locale.ROOT));
        if (side!=FJLEnvironment.CLIENT && side!=FJLEnvironment.SERVER) throw new IllegalArgumentException("Expected CLIENT or SERVER");
        // Read installed loose class overrides the same way the runtime override stage selects them.
        System.setProperty("fjl.game.root", game.toString());
        List<URL> paths=new ArrayList<>(); paths.add(game.toUri().toURL());
        Path java=game.resolve("java"); if(Files.isDirectory(java)) paths.add(java.toUri().toURL());
        if (gameJar != null) paths.add(gameJar.toUri().toURL());
        for(Path dir:List.of(game,java)) if(Files.isDirectory(dir)) try(var files=Files.list(dir)) {
            for(Path jar:files.filter(p->p.toString().endsWith(".jar")).sorted().toList()) paths.add(jar.toUri().toURL());
        }
        StartupPayloadPolicy payloadPolicy=StartupPayloadPolicy.create(
                game,LoaderBootstrapConfig.resolve(null).isStalePayloadGuard(),quiet);
        var overrides = new InstalledClassOverrideStage(quiet, game, payloadPolicy);
        var gameCompatibility = GameCompatibilityPlan.inspect(gameJar, overrides, quiet);
        var legacy = gameCompatibility.legacy();
        List<Map<String,Object>> reports=new ArrayList<>(); Map<String,List<Map<String,Object>>> ownership=new HashMap<>();
        List<DiscoveredPlugin> compatibility = new ArrayList<>();
        List<Path> modRoots = new ArrayList<>();
        String[] inputs=opts.get("plugins").split(";",-1); if(inputs.length>128) throw new IllegalArgumentException("At most 128 selected plugins");
        try(var resources=new URLClassLoader(paths.toArray(URL[]::new),getClass().getClassLoader())) {
            for(String input:inputs) {
                Path path=Path.of(input).toAbsolutePath().normalize(); Map<String,Object> report=new LinkedHashMap<>();reports.add(report); report.put("input",path.toString());
                try {
                    Path jar;PluginManifest manifest;
                    DiscoveredPlugin candidate = null;
                    if(Files.isDirectory(path)) {
                        modRoots.add(path);
                        var plugin=ZombieBuddyDiscovery.discover(path,"offline",build.getRaw());
                        if(plugin==null) throw new IllegalArgumentException("No ZombieBuddy Java metadata; supply a native FJL JAR directly");
                        jar=plugin.getJarPath();manifest=plugin.getManifest(); report.put("format","ZombieBuddy");
                        report.put("id",plugin.getId());report.put("sha256",plugin.getSha256());
                        reportLinkage(jar, resources, payloadPolicy, legacy, report, opts.containsKey("strict-linkage"));
                        String gameRefusal = plugin.getZombieBuddyMetadata().gameVersionRefusal(build.getVersion());
                        if (gameRefusal != null) throw new IllegalArgumentException(gameRefusal);
                        candidate = plugin;
                    } else {
                        jar=path;manifest=new PluginManifestParser().parseJar(jar);report.put("format","FJL");
                        report.put("id",manifest.getId());report.put("sha256",HashUtil.sha256(jar));
                        reportLinkage(jar, resources, payloadPolicy, legacy, report, opts.containsKey("strict-linkage"));
                        if(!manifest.supportsBuild(build)) throw new IllegalArgumentException("Build not supported by manifest");
                        if(!new ProtectedPackageScanner().findProtectedPackages(jar).isEmpty()) throw new IllegalArgumentException("Protected packages bundled");
                        if(manifest.isTransforming()) {
                            var checked=FJLMixinBootstrap.preflightPlugin(jar,manifest,side,build,quiet,resources,payloadPolicy);
                            report.put("configs",checked.configResources());report.put("skippedConfigs",checked.skippedConfigs());report.put("notApplicableConfigs",checked.notApplicableConfigs());
                        }
                    }
                    if(manifest.getEnvironment()!=PluginEnvironment.BOTH && !manifest.getEnvironment().name().equals(side.name())) throw new IllegalArgumentException("Plugin is for a different side");
                    if(candidate != null) compatibility.add(candidate);
                    try(var archive=new JarFile(jar.toFile())) {
                        archive.stream().filter(e->e.getName().endsWith(".class") && !e.getName().equals("module-info.class"))
                            .forEach(e->ownership.computeIfAbsent(e.getName(),ignored->new ArrayList<>()).add(report));
                    }
                    report.put("admitted",true);
                } catch(Exception failure) { report.put("admitted",false);report.put("reason",failure.getMessage()==null ? failure.toString() : failure.getMessage()); }
            }
            var aliases = gameCompatibility.supportsRenamedModIds()
                    ? ModIdAliases.read(modRoots, build.getVersion(), quiet) : ModIdAliases.EMPTY;
            Map<String,Object> analysis = ZombieBuddyInspector.inspectSelected(compatibility, resources, legacy, aliases);
            Map<?,?> refused = (Map<?,?>) analysis.get("refusals"), capabilities = (Map<?,?>) analysis.get("plugins");
            for (Map<String,Object> report : reports) if ("ZombieBuddy".equals(report.get("format"))) {
                Object id = report.get("id");
                if (capabilities.containsKey(id)) report.put("capabilities", capabilities.get(id));
                if (refused.containsKey(id)) { report.put("admitted", false); report.put("reason", refused.get(id)); }
            }
        }
        List<Map<String,Object>> conflicts=new ArrayList<>();
        ownership.forEach((name,owners)-> {if(owners.size()>1) {
            conflicts.add(Map.of("class",name,"owners",owners.stream().map(r->r.get("input")).toList()));
            owners.forEach(r->{r.put("admitted",false);r.put("reason","Duplicate class ownership in selected set; see conflicts");});
        }});
        boolean ok=reports.stream().allMatch(r->Boolean.TRUE.equals(r.get("admitted")));
        CommandResult result=ok ? CommandResult.ok("preflight","Offline bytecode checks passed") : CommandResult.fail(6,"preflight","One or more plugins refused");
        artifactBuild.ifPresent(actual -> result.detail("artifactBuild", actual.getRaw())
                .detail("buildMatchesArtifact", actual.getVersion().equals(build.getVersion())
                        && (build.getRevision().isEmpty() || actual.getRevision().equals(build.getRevision()))));
        return result.detail("build",build.getRaw()).detail("side",side.name()).detail("plugins",reports).detail("conflicts",conflicts)
            .detail("startupPayloadGuard",payloadPolicy.diagnostics())
            .detail("legacyGameCalls", legacy.symbols())
            .detail("scope","Bytecode admission only; does not run mods or prove Lua/world/multiplayer behavior");
    }

    private static void reportLinkage(Path jar, ClassLoader resources, StartupPayloadPolicy policy,
                                      LegacyGameCalls legacy, Map<String, Object> report, boolean strict) throws java.io.IOException {
        var linkage = GameLinkageAudit.inspect(name -> {
            byte[] stock = policy.guardedClassBytes(name.substring(0, name.length() - ".class".length()));
            return stock == null ? resources.getResourceAsStream(name) : new ByteArrayInputStream(stock);
        }, List.of(jar), legacy);
        report.put("gameLinkage", linkage);
        if (strict && !linkage.unresolved().isEmpty()) {
            throw new IllegalArgumentException(linkage.unresolved().size() + " unresolved game references recorded in gameLinkage");
        }
    }
}
