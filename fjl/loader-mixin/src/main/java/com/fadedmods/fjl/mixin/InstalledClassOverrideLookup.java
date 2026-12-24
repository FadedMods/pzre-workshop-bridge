package com.fadedmods.fjl.mixin;

import com.fadedmods.fjl.transform.InstalledClassOverrideStage;
import com.fadedmods.fjl.transform.StartupPayloadPolicy;

import java.io.ByteArrayInputStream;
import java.io.IOException;
import java.io.InputStream;
import java.nio.file.Files;
import java.nio.file.Path;
import java.util.Objects;

/**
 * Shares the runtime's startup stock selection and ordinary loose-file fallback
 * (see {@code InstalledClassOverrideStage}) with preflight and Mixin metadata reads.
 */
final class InstalledClassOverrideLookup {

    private static volatile StartupPayloadPolicy payloadPolicy;

    private InstalledClassOverrideLookup() {
    }

    static synchronized void configurePayloadPolicy(StartupPayloadPolicy policy) {
        Objects.requireNonNull(policy, "policy");
        if (payloadPolicy != null && payloadPolicy != policy) {
            throw new IllegalStateException("The startup payload selection policy is already configured");
        }
        payloadPolicy = policy;
    }

    static byte[] guardedBytes(String name) {
        StartupPayloadPolicy policy = payloadPolicy;
        return policy == null || name == null ? null : policy.guardedClassBytes(name.replace('\\', '/'));
    }

    /** Uses the same startup selection as the first runtime transformer, before loose lookup. */
    static InputStream openSelectedOverride(String name) throws IOException {
        return openSelectedOverride(name, null);
    }

    /** An explicit offline policy is scoped to that preflight, without replacing runtime state. */
    static InputStream openSelectedOverride(String name, StartupPayloadPolicy policy) throws IOException {
        StartupPayloadPolicy active = policy == null ? payloadPolicy : policy;
        String internal = internalName(name);
        byte[] guarded = active == null ? null : active.guardedClassBytes(internal);
        if (guarded != null) {
            return new ByteArrayInputStream(guarded);
        }
        Path loose = active == null ? find(name) : active.findLooseClass(internal);
        return loose == null ? null : Files.newInputStream(loose);
    }

    /** @param name binary (dotted) or internal (slashed) class name */
    static Path find(String name) {
        String internal = internalName(name);
        StartupPayloadPolicy active = payloadPolicy;
        if (active != null) {
            return active.findLooseClass(internal);
        }
        String gameRootProperty = System.getProperty("fjl.game.root");
        if (gameRootProperty == null || gameRootProperty.isBlank()) {
            return null;
        }
        try {
            return InstalledClassOverrideStage.findLooseClass(Path.of(gameRootProperty), internal);
        } catch (RuntimeException ignored) {
            return null;
        }
    }

    private static String internalName(String name) {
        return name == null ? null : name.replace('.', '/').replace('\\', '/');
    }
}
