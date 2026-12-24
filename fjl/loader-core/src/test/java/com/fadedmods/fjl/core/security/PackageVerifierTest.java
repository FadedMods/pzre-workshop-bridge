package com.fadedmods.fjl.core.security;

import com.fadedmods.fjl.core.log.FJLLoggerImpl;
import com.fadedmods.fjl.core.util.HashUtil;
import org.junit.jupiter.api.Test;
import org.junit.jupiter.api.io.TempDir;

import java.nio.file.Files;
import java.nio.file.Path;

import static org.junit.jupiter.api.Assertions.assertFalse;
import static org.junit.jupiter.api.Assertions.assertTrue;

class PackageVerifierTest {

    @TempDir
    Path dir;

    @Test
    void warnUnsignedAccepts() throws Exception {
        Path pkg = dir.resolve("p.jar");
        Files.writeString(pkg, "data");
        String hash = HashUtil.sha256(pkg);
        PackageVerifier v = new PackageVerifier(FJLLoggerImpl.bootstrap(false), SignaturePolicy.WARN_UNSIGNED);
        var r = v.verify(pkg, hash, null);
        assertTrue(r.accepted());
        assertTrue(r.hashOk());
        assertFalse(r.signed());
    }

    @Test
    void requireSignatureRejectsUnsigned() throws Exception {
        Path pkg = dir.resolve("p.jar");
        Files.writeString(pkg, "data");
        String hash = HashUtil.sha256(pkg);
        PackageVerifier v = new PackageVerifier(FJLLoggerImpl.bootstrap(false), SignaturePolicy.REQUIRE_TRUSTED_SIGNATURE);
        var r = v.verify(pkg, hash, null);
        assertFalse(r.accepted());
    }

    @Test
    void hashMismatchRejected() throws Exception {
        Path pkg = dir.resolve("p.jar");
        Files.writeString(pkg, "data");
        PackageVerifier v = new PackageVerifier(FJLLoggerImpl.bootstrap(false), SignaturePolicy.ALLOW_UNSIGNED);
        var r = v.verify(pkg, "0".repeat(64), null);
        assertFalse(r.accepted());
        assertFalse(r.hashOk());
    }
}
