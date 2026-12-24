package com.fadedmods.fjl.transform;

import com.fadedmods.fjl.api.FJLLogger;

import java.io.IOException;
import java.lang.instrument.ClassFileTransformer;
import java.nio.file.Files;
import java.nio.file.Path;
import java.security.ProtectionDomain;
import java.util.Arrays;
import java.util.List;
import java.util.Set;
import java.util.concurrent.ConcurrentHashMap;
import java.util.jar.JarFile;

/**
 * Selects an installed loose class file (for example a PZ Optimized replacement of
 * {@code zombie/characters/IsoGameCharacter}) as the class bytes for every later stage.
 * <p>
 * This stage must be registered as a retransformation-incapable transformer before
 * the Mixin transformer. The JVM runs incapable transformers first, in registration
 * order, and caches their combined output for later retransforms. Mixins and the ASM
 * compat hooks therefore transform the installed override instead of the jar copy,
 * and no later stage substitutes raw disk bytes over their work.
 */
public final class InstalledClassOverrideStage implements ClassFileTransformer {

    private final FJLLogger logger;
    private final Path classRoot;
    private final StartupPayloadPolicy payloadPolicy;
    private final Set<String> selected = ConcurrentHashMap.newKeySet();

    public InstalledClassOverrideStage(FJLLogger logger, Path gameRoot) {
        this(logger, gameRoot, null);
    }

    public InstalledClassOverrideStage(FJLLogger logger, Path gameRoot, StartupPayloadPolicy payloadPolicy) {
        this.logger = logger;
        this.classRoot = payloadPolicy != null ? payloadPolicy.classRoot()
                : gameRoot == null ? null : StartupPayloadPolicy.payloadRoot(gameRoot.toAbsolutePath().normalize());
        this.payloadPolicy = payloadPolicy;
    }

    @Override
    public byte[] transform(
            ClassLoader loader,
            String className,
            Class<?> classBeingRedefined,
            ProtectionDomain protectionDomain,
            byte[] classfileBuffer
    ) {
        if (className == null || classfileBuffer == null || excluded(className)) {
            return null;
        }
        byte[] guarded = payloadPolicy == null ? null : payloadPolicy.guardedClassBytes(className);
        if (guarded != null) {
            // Return stock explicitly even when '.' supplied stale incoming bytes.
            // Do not fall through to the ordinary loose-file selection below.
            return guarded;
        }
        Path file = resolve(className);
        if (file == null) {
            return null;
        }
        try {
            byte[] loose = Files.readAllBytes(file);
            if (loose.length == 0) {
                return null;
            }
            boolean incomingMatches = Arrays.equals(loose, classfileBuffer);
            if (selected.add(className)) {
                var source = protectionDomain == null ? null : protectionDomain.getCodeSource();
                logger.info("Using installed class override " + className + " from " + file
                        + " (JVM class source: " + (source == null ? "unavailable" : source.getLocation())
                        + "; " + (incomingMatches ? "incoming bytes match" : "replacing incoming bytes") + ")");
            }
            return incomingMatches ? null : loose;
        } catch (IOException e) {
            logger.warn("Could not read installed class override " + file, e);
            return null;
        }
    }

    /** Internal names whose installed override was selected so far. */
    public List<String> getSelectedOverrides() {
        return selected.stream().sorted().toList();
    }

    /** Resolve target bytes in the same order as the runtime stage, without defining a class. */
    public byte[] readTarget(String className, JarFile gameJar) throws IOException {
        byte[] guarded = payloadPolicy == null ? null : payloadPolicy.guardedClassBytes(className);
        if (guarded != null) {
            return guarded;
        }
        Path loose = resolve(className);
        if (loose != null) {
            byte[] bytes = Files.readAllBytes(loose);
            if (bytes.length > 0) {
                return bytes;
            }
        }
        var entry = gameJar.getJarEntry(className + ".class");
        if (entry == null) {
            throw new IOException("Class missing: " + className);
        }
        try (var stream = gameJar.getInputStream(entry)) {
            return stream.readAllBytes();
        }
    }

    Path resolve(String className) {
        return findInClassRoot(classRoot, className);
    }

    /** Resolves ordinary loose classes when a startup policy is not available. */
    public static Path findLooseClass(Path gameRoot, String internalName) {
        return gameRoot == null ? null
                : findInClassRoot(StartupPayloadPolicy.payloadRoot(gameRoot.toAbsolutePath().normalize()), internalName);
    }

    static Path findInClassRoot(Path classRoot, String className) {
        if (classRoot == null || className == null || className.isBlank() || className.indexOf('.') >= 0
                || className.indexOf(':') >= 0 || excluded(className)) {
            return null;
        }
        Path file = classRoot.resolve(className + ".class").normalize();
        if (!file.startsWith(classRoot) || !Files.isRegularFile(file)) {
            return null;
        }
        return file;
    }

    static boolean excluded(String className) {
        return (className.startsWith("com/fadedmods/fjl/") && !className.startsWith("com/fadedmods/fjl/it/"))
                || className.startsWith("java/")
                || className.startsWith("jdk/")
                || className.startsWith("sun/");
    }
}
