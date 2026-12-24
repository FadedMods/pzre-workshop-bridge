package com.fadedmods.fjl.mixin;

import org.spongepowered.asm.mixin.transformer.IMixinTransformer;

import java.lang.instrument.ClassFileTransformer;
import java.security.ProtectionDomain;
import java.util.Arrays;

final class FJLMixinClassFileTransformer implements ClassFileTransformer {

    private static final byte[] INVALID_REQUIRED_TRANSFORM = {0x46, 0x4a, 0x4c};
    private static final ThreadLocal<Boolean> RECOVERING = ThreadLocal.withInitial(() -> Boolean.FALSE);

    @Override
    public byte[] transform(
            ClassLoader loader,
            String className,
            Class<?> classBeingRedefined,
            ProtectionDomain protectionDomain,
            byte[] classfileBuffer
    ) {
        if (className == null || classfileBuffer == null || shouldSkip(className)) {
            return null;
        }
        FJLMixinRuntime.observeClassLoader(loader);
        String binaryName = className.replace('/', '.');
        IMixinTransformer transformer = FJLMixinRuntime.getTransformer();
        if (transformer == null) {
            return null;
        }
        // The earlier stage already selected guarded stock or the loose override. Do not read
        // raw bytes over classfileBuffer here: later transforms must retain the earlier work.
        boolean override = InstalledClassOverrideLookup.guardedBytes(className) == null
                && InstalledClassOverrideLookup.find(className) != null
                && FJLMixinRuntime.hasTarget(binaryName);
        try {
            byte[] transformed = transformer.transformClassBytes(binaryName, binaryName, classfileBuffer);
            if (transformed == null || transformed == classfileBuffer
                    || Arrays.equals(transformed, classfileBuffer)) {
                if (override) {
                    FJLMixinRuntime.getLogger().warn("No Mixin changed installed class override " + binaryName
                            + " (registered: " + FJLMixinRuntime.describeTarget(binaryName) + ")");
                }
                return null;
            }
            FJLMixinRuntime.recordSuccess(binaryName);
            if (override) {
                FJLMixinRuntime.recordOverride(binaryName, transformed);
            }
            return transformed;
        } catch (Throwable failure) {
            if (!RECOVERING.get() && MixinInjectionRecovery.retireFromFailure(failure)) {
                FJLMixinRuntime.getLogger().warn("Retired the mixin that failed on " + binaryName
                        + " and retrying the remaining mixins");
                RECOVERING.set(Boolean.TRUE);
                try {
                    return transform(loader, className, classBeingRedefined, protectionDomain, classfileBuffer);
                } finally {
                    RECOVERING.set(Boolean.FALSE);
                }
            }
            FJLMixinRuntime.recordFailure(binaryName, failure);
            String owner = FJLMixinRuntime.describeTarget(binaryName);
            FJLMixinRuntime.getLogger().error("Mixin transformation failed for " + binaryName
                    + (override ? " [installed class override]" : "") + " (" + owner + ")", failure);
            if (FJLMixinRuntime.isRequiredTarget(binaryName)) {
                FJLMixinRuntime.getLogger().error("Failing class definition because a required Mixin did not apply: "
                        + owner);
                return INVALID_REQUIRED_TRANSFORM.clone();
            }
            FJLMixinRuntime.getLogger().warn("Optional Mixin failed; using the incoming class bytes for "
                    + binaryName + (override ? " (installed class override, without Mixins)" : ""));
            return null;
        }
    }

    private static boolean shouldSkip(String className) {
        return className.startsWith("java/")
                || className.startsWith("jdk/")
                || className.startsWith("sun/")
                || className.startsWith("org/spongepowered/")
                || className.startsWith("com/fadedmods/fjl/");
    }
}
