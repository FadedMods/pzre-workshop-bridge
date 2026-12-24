package com.fadedmods.fjl.core.security;

import com.fadedmods.fjl.api.FJLLogger;
import com.fadedmods.fjl.core.util.HashUtil;

import java.io.IOException;
import java.nio.charset.StandardCharsets;
import java.nio.file.Files;
import java.nio.file.Path;
import java.security.KeyFactory;
import java.security.PublicKey;
import java.security.Signature;
import java.security.spec.X509EncodedKeySpec;
import java.util.Base64;
import java.util.HashMap;
import java.util.Map;

/**
 * SHA-256 + optional Ed25519 signature verification for installer packages.
 */
public final class PackageVerifier {

    public record VerificationResult(boolean accepted, String message, boolean signed, boolean hashOk) {
    }

    private final FJLLogger logger;
    private final SignaturePolicy policy;
    private final Map<String, PublicKey> trustedKeys = new HashMap<>();

    public PackageVerifier(FJLLogger logger, SignaturePolicy policy) {
        this.logger = logger;
        this.policy = policy == null ? SignaturePolicy.WARN_UNSIGNED : policy;
    }

    public void addTrustedKey(String name, byte[] x509Encoded) throws Exception {
        PublicKey key = KeyFactory.getInstance("Ed25519")
                .generatePublic(new X509EncodedKeySpec(x509Encoded));
        trustedKeys.put(name, key);
    }

    public void addTrustedKeyBase64(String name, String base64) throws Exception {
        addTrustedKey(name, Base64.getDecoder().decode(base64));
    }

    public VerificationResult verify(Path packageFile, String expectedSha256, byte[] signatureBytes) throws IOException {
        String actual = HashUtil.sha256(packageFile);
        boolean hashOk = expectedSha256 != null
                && expectedSha256.equalsIgnoreCase(actual);
        if (expectedSha256 != null && !hashOk) {
            String msg = "SHA-256 mismatch for " + packageFile.getFileName()
                    + " expected=" + expectedSha256 + " actual=" + actual;
            logger.error(msg);
            return new VerificationResult(false, msg, false, false);
        }

        if (signatureBytes == null || signatureBytes.length == 0) {
            return switch (policy) {
                case ALLOW_UNSIGNED -> new VerificationResult(true, "unsigned allowed", false, hashOk);
                case WARN_UNSIGNED -> {
                    logger.warn("Package " + packageFile.getFileName() + " is unsigned (policy=WARN_UNSIGNED)");
                    yield new VerificationResult(true, "unsigned with warning", false, hashOk);
                }
                case REQUIRE_TRUSTED_SIGNATURE -> {
                    String msg = "Package " + packageFile.getFileName()
                            + " is unsigned but policy requires trusted signature";
                    logger.error(msg);
                    yield new VerificationResult(false, msg, false, hashOk);
                }
            };
        }

        if (trustedKeys.isEmpty()) {
            String msg = "Signature present but no trusted keys configured";
            if (policy == SignaturePolicy.REQUIRE_TRUSTED_SIGNATURE) {
                logger.error(msg);
                return new VerificationResult(false, msg, true, hashOk);
            }
            logger.warn(msg);
            return new VerificationResult(true, msg, true, hashOk);
        }

        byte[] data = Files.readAllBytes(packageFile);
        for (Map.Entry<String, PublicKey> e : trustedKeys.entrySet()) {
            try {
                Signature sig = Signature.getInstance("Ed25519");
                sig.initVerify(e.getValue());
                sig.update(data);
                if (sig.verify(signatureBytes)) {
                    logger.info("Package verified with trusted key " + e.getKey());
                    return new VerificationResult(true, "signed by " + e.getKey(), true, hashOk);
                }
            } catch (Exception ex) {
                logger.warn("Signature check failed for key " + e.getKey(), ex);
            }
        }
        String msg = "No trusted key validated signature for " + packageFile.getFileName();
        logger.error(msg);
        return new VerificationResult(false, msg, true, hashOk);
    }

    public static SignaturePolicy parsePolicy(String text) {
        if (text == null || text.isBlank()) {
            return SignaturePolicy.WARN_UNSIGNED;
        }
        return SignaturePolicy.valueOf(text.trim().toUpperCase());
    }

    public static byte[] readSignatureFile(Path sigFile) throws IOException {
        if (sigFile == null || !Files.isRegularFile(sigFile)) {
            return null;
        }
        String raw = Files.readString(sigFile, StandardCharsets.UTF_8).trim();
        try {
            return Base64.getDecoder().decode(raw);
        } catch (IllegalArgumentException e) {
            return Files.readAllBytes(sigFile);
        }
    }
}
