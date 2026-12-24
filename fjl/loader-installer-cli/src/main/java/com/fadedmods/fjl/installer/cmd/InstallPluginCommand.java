package com.fadedmods.fjl.installer.cmd;

import com.fadedmods.fjl.api.LoaderConstants;
import com.fadedmods.fjl.api.PluginManifest;
import com.fadedmods.fjl.core.manifest.PluginManifestParser;
import com.fadedmods.fjl.core.scan.ProtectedPackageScanner;
import com.fadedmods.fjl.core.security.PackageVerifier;
import com.fadedmods.fjl.core.security.SignaturePolicy;
import com.fadedmods.fjl.core.util.HashUtil;
import com.fadedmods.fjl.installer.FJLInstallerMain;
import com.fadedmods.fjl.installer.InstallerStderrLogger;
import com.fadedmods.fjl.installer.install.InstallerFileOps;
import com.fadedmods.fjl.installer.install.PzInstallDetector;

import java.nio.file.Files;
import java.nio.file.Path;
import java.util.Base64;
import java.util.List;
import java.util.Map;

public final class InstallPluginCommand {

    public CommandResult execute(Map<String, String> opts) throws Exception {
        if (!opts.containsKey("package")) {
            return CommandResult.fail(FJLInstallerMain.EXIT_USAGE, "install-plugin", "Missing --package");
        }
        Path pkg = Path.of(opts.get("package")).toAbsolutePath().normalize();
        if (!Files.isRegularFile(pkg) || !pkg.getFileName().toString().endsWith(".jar")) {
            return CommandResult.fail(FJLInstallerMain.EXIT_FAILED, "install-plugin", "Package must be a plugin JAR");
        }

        PluginManifest manifest = new PluginManifestParser().parseJar(pkg);
        List<String> protectedClasses = new ProtectedPackageScanner().findProtectedPackages(pkg);
        if (!protectedClasses.isEmpty()) {
            return CommandResult.fail(FJLInstallerMain.EXIT_FAILED, "install-plugin",
                    "Plugin bundles protected classes: " + protectedClasses);
        }
        String hash = HashUtil.sha256(pkg);

        SignaturePolicy policy;
        try {
            policy = PackageVerifier.parsePolicy(opts.get("signature-policy"));
        } catch (IllegalArgumentException e) {
            return CommandResult.fail(FJLInstallerMain.EXIT_USAGE, "install-plugin",
                    "Invalid --signature-policy (use ALLOW_UNSIGNED, WARN_UNSIGNED, or REQUIRE_TRUSTED_SIGNATURE)");
        }
        PackageVerifier verifier = new PackageVerifier(new InstallerStderrLogger(), policy);
        if (opts.containsKey("trusted-key")) {
            addTrustedKey(verifier, Path.of(opts.get("trusted-key")));
        }
        byte[] signature = opts.containsKey("signature")
                ? PackageVerifier.readSignatureFile(Path.of(opts.get("signature"))) : null;
        PackageVerifier.VerificationResult verification =
                verifier.verify(pkg, opts.get("sha256"), signature);
        if (!verification.accepted()) {
            return CommandResult.fail(FJLInstallerMain.EXIT_FAILED, "install-plugin", verification.message())
                    .detail("sha256", hash)
                    .detail("signaturePolicy", policy.name());
        }

        Path gameDir = StatusCommand.resolveGameDir(opts).toAbsolutePath().normalize();
        PzInstallDetector.Detection detection = new PzInstallDetector().detect(gameDir);
        if (!detection.valid()) {
            return CommandResult.fail(FJLInstallerMain.EXIT_INVALID_TARGET, "install-plugin", detection.reason());
        }
        gameDir = detection.root();
        Path loaderHome = gameDir.resolve(LoaderConstants.LOADER_DIR_NAME);
        if (!Files.isRegularFile(loaderHome.resolve(LoaderConstants.AGENT_JAR_NAME))) {
            return CommandResult.fail(FJLInstallerMain.EXIT_NOT_INSTALLED, "install-plugin",
                    "FJL is not installed under " + gameDir + "; run install-client/server first");
        }
        Path plugins = loaderHome.resolve("plugins");
        Files.createDirectories(plugins);
        Path dest = plugins.resolve(manifest.getId().replace('.', '-') + ".jar");
        boolean replacing = Files.isRegularFile(dest);
        InstallerFileOps.copyAtomically(pkg, dest);

        return CommandResult.ok("install-plugin", "Installed plugin " + manifest.getId())
                .file(replacing ? "modified" : "created", dest.toString(),
                        "always-enabled standalone plugin jar")
                .detail("gameDir", gameDir.toString())
                .detail("pluginId", manifest.getId())
                .detail("version", manifest.getVersion().getRaw())
                .detail("sha256", hash)
                .detail("signaturePolicy", policy.name())
                .detail("signatureState", verification.message());
    }

    private static void addTrustedKey(PackageVerifier verifier, Path keyFile) throws Exception {
        byte[] raw = Files.readAllBytes(keyFile);
        try {
            String text = new String(raw, java.nio.charset.StandardCharsets.UTF_8).trim();
            verifier.addTrustedKey(keyFile.getFileName().toString(), Base64.getDecoder().decode(text));
        } catch (IllegalArgumentException e) {
            verifier.addTrustedKey(keyFile.getFileName().toString(), raw);
        }
    }

}
