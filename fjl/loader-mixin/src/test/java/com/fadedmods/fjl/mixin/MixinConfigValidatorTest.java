package com.fadedmods.fjl.mixin;

import com.fadedmods.fjl.api.FJLCompatibilityException;
import com.fadedmods.fjl.api.FJLEnvironment;
import com.fadedmods.fjl.api.FJLGameBuild;
import com.fadedmods.fjl.api.FJLLogger;
import com.fadedmods.fjl.api.FJLVersion;
import com.fadedmods.fjl.api.PluginEnvironment;
import com.fadedmods.fjl.api.PluginManifest;
import org.junit.jupiter.api.BeforeEach;
import org.junit.jupiter.api.Test;
import org.junit.jupiter.api.io.TempDir;
import org.spongepowered.asm.mixin.Mixin;
import org.spongepowered.asm.mixin.injection.At;
import org.spongepowered.asm.mixin.injection.Inject;
import org.spongepowered.asm.mixin.injection.callback.CallbackInfo;

import java.io.InputStream;
import java.nio.charset.StandardCharsets;
import java.nio.file.Files;
import java.nio.file.Path;
import java.util.List;
import java.util.Map;
import java.util.jar.JarEntry;
import java.util.jar.JarFile;
import java.util.jar.JarOutputStream;

import static org.junit.jupiter.api.Assertions.assertEquals;
import static org.junit.jupiter.api.Assertions.assertNotNull;
import static org.junit.jupiter.api.Assertions.assertThrows;
import static org.junit.jupiter.api.Assertions.assertTrue;

class MixinConfigValidatorTest {

    @TempDir
    Path temp;

    private MixinConfigValidator validator;

    @BeforeEach
    void configureRuntime() {
        FJLLogger logger = new TestLogger();
        FJLMixinRuntime.configure(null, logger, FJLEnvironment.CLIENT);
        validator = new MixinConfigValidator(logger, FJLGameBuild.parse("42.20.0 test"));
    }

    @Test
    void acceptsExactDescriptorWithoutLoadingTarget() throws Exception {
        Path jarPath = pluginJar(ValidMixin.class, validConfig("ValidMixin", true));
        try (JarFile jar = new JarFile(jarPath.toFile())) {
            MixinConfigValidator.Validation result = validator.validate(jar, manifest(), "test.mixins.json");
            assertNotNull(result.config());
            assertEquals(List.of(Target.class.getName()), result.config().targetClasses());
            assertTrue(result.config().failClosed());
        }
    }

    @Test
    void acceptsMethodNameStartingWithL() throws Exception {
        Path jarPath = pluginJar(LoadNamedMixin.class, validConfig("LoadNamedMixin", true));
        try (JarFile jar = new JarFile(jarPath.toFile())) {
            MixinConfigValidator.Validation result = validator.validate(jar, manifest(), "test.mixins.json");
            assertNotNull(result.config(), result.skipReason());
            assertEquals(List.of(Target.class.getName()), result.config().targetClasses());
        }
    }

    @Test
    void rejectsInjectorWithoutExactDescriptor() throws Exception {
        Path jarPath = pluginJar(InexactMixin.class, validConfig("InexactMixin", true));
        try (JarFile jar = new JarFile(jarPath.toFile())) {
            FJLCompatibilityException failure = assertThrows(FJLCompatibilityException.class,
                    () -> validator.validate(jar, manifest(), "test.mixins.json"));
            assertTrue(failure.getMessage().contains("exact name and JVM descriptor"), failure.getMessage());
        }
    }

    @Test
    void rejectsConfigOutsidePremainPhase() throws Exception {
        String config = validConfig("ValidMixin", true).replace("@env(PREINIT)", "@env(DEFAULT)");
        Path jarPath = pluginJar(ValidMixin.class, config);
        try (JarFile jar = new JarFile(jarPath.toFile())) {
            FJLCompatibilityException failure = assertThrows(FJLCompatibilityException.class,
                    () -> validator.validate(jar, manifest(), "test.mixins.json"));
            assertTrue(failure.getMessage().contains("PREINIT"), failure.getMessage());
        }
    }

    @Test
    void omitsOnlyTheMixinWhoseInvokeSiteIsGone() throws Exception {
        String config = """
                {
                  "required": true,
                  "minVersion": "0.8.7",
                  "target": "@env(PREINIT)",
                  "compatibilityLevel": "JAVA_25",
                  "package": "com.fadedmods.fjl.mixin",
                  "mixins": ["MixinConfigValidatorTest$ValidMixin", "MixinConfigValidatorTest$MissingInvokeMixin"],
                  "injectors": {"defaultRequire": 1}
                }
                """;
        Path path = temp.resolve("plugin.jar");
        try (JarOutputStream output = new JarOutputStream(Files.newOutputStream(path))) {
            addClass(output, Target.class);
            addClass(output, ValidMixin.class);
            addClass(output, MissingInvokeMixin.class);
            output.putNextEntry(new JarEntry("test.mixins.json"));
            output.write(config.getBytes(StandardCharsets.UTF_8));
            output.closeEntry();
        }
        try (JarFile jar = new JarFile(path.toFile())) {
            MixinConfigValidator.Validation result = validator.validate(jar, manifest(), "test.mixins.json");
            assertNotNull(result.config(), result.skipReason());
            assertEquals(List.of("MixinConfigValidatorTest$ValidMixin"), result.config().mixinClasses());
            assertEquals(List.of("MixinConfigValidatorTest$MissingInvokeMixin"), result.config().omittedMixinClasses());
            assertEquals(List.of(Target.class.getName()), result.config().targetClasses());
        }
    }

    @Test
    void skipsOptionalConfigWhenTargetIsMissing() throws Exception {
        Path jarPath = pluginJar(MissingTargetMixin.class, validConfig("MissingTargetMixin", false));
        try (JarFile jar = new JarFile(jarPath.toFile())) {
            MixinConfigValidator.Validation result = validator.validate(jar, manifest(), "test.mixins.json");
            assertEquals(null, result.config());
            assertTrue(result.skipReason().contains("Target class not found"));
        }
    }

    @Test
    void optionalVariantForAnotherBuildIsReportedNotApplicable() throws Exception {
        String config = withBuilds(validConfig("AbsentMethodMixin", false), "\"42.20.*\"");
        Path jarPath = pluginJar(AbsentMethodMixin.class, config);
        RecordingLogger logger = new RecordingLogger();
        MixinConfigValidator rc2 = new MixinConfigValidator(logger, FJLGameBuild.parse("42.23.0 a394c913e1"));
        try (JarFile jar = new JarFile(jarPath.toFile())) {
            MixinConfigValidator.Validation result = rc2.validate(jar, manifest(), "test.mixins.json");
            assertEquals(null, result.config());
            assertTrue(result.notApplicable(), result.skipReason());
            assertTrue(result.skipReason().contains("Target method not found"), result.skipReason());
            assertEquals(0, logger.warnings);
            assertTrue(logger.infos > 0);
        }
    }

    @Test
    void optionalVariantFailingOnItsOwnDeclaredBuildStillWarns() throws Exception {
        String config = withBuilds(validConfig("AbsentMethodMixin", false), "\"42.20.*\"");
        Path jarPath = pluginJar(AbsentMethodMixin.class, config);
        RecordingLogger logger = new RecordingLogger();
        MixinConfigValidator declared = new MixinConfigValidator(logger, FJLGameBuild.parse("42.20.4"));
        MixinConfigValidator unknown = new MixinConfigValidator(logger, FJLGameBuild.unknown());
        try (JarFile jar = new JarFile(jarPath.toFile())) {
            assertTrue(!declared.validate(jar, manifest(), "test.mixins.json").notApplicable());
            assertTrue(!unknown.validate(jar, manifest(), "test.mixins.json").notApplicable());
            assertEquals(2, logger.warnings);
        }
    }

    @Test
    void undeclaredOptionalSkipKeepsWarningAndDeclaredApplicableConfigStillAttaches() throws Exception {
        Path missing = pluginJar(AbsentMethodMixin.class, validConfig("AbsentMethodMixin", false));
        try (JarFile jar = new JarFile(missing.toFile())) {
            MixinConfigValidator.Validation result = validator.validate(jar, manifest(), "test.mixins.json");
            assertTrue(!result.notApplicable());
        }
        // A variant whose target exists attaches even on a build it did not declare.
        Path valid = pluginJar(ValidMixin.class, withBuilds(validConfig("ValidMixin", false), "\"42.99.*\""));
        try (JarFile jar = new JarFile(valid.toFile())) {
            assertNotNull(validator.validate(jar, manifest(), "test.mixins.json").config());
        }
    }

    @Test
    void malformedBuildDeclarationIsRejected() throws Exception {
        Path jarPath = pluginJar(ValidMixin.class, withBuilds(validConfig("ValidMixin", false), "42"));
        try (JarFile jar = new JarFile(jarPath.toFile())) {
            assertThrows(FJLCompatibilityException.class, () -> validator.validate(jar, manifest(), "test.mixins.json"));
        }
    }

    private static String withBuilds(String config, String builds) {
        return config.replace("\"required\":", "\"fjlBuilds\": [" + builds + "],\n  \"required\":");
    }

    private Path pluginJar(Class<?> mixinClass, String config) throws Exception {
        Path path = temp.resolve("plugin.jar");
        try (JarOutputStream output = new JarOutputStream(Files.newOutputStream(path))) {
            addClass(output, Target.class);
            addClass(output, mixinClass);
            output.putNextEntry(new JarEntry("test.mixins.json"));
            output.write(config.getBytes(StandardCharsets.UTF_8));
            output.closeEntry();
        }
        return path;
    }

    private static void addClass(JarOutputStream output, Class<?> type) throws Exception {
        String resource = type.getName().replace('.', '/') + ".class";
        output.putNextEntry(new JarEntry(resource));
        try (InputStream input = type.getClassLoader().getResourceAsStream(resource)) {
            assertNotNull(input, resource);
            input.transferTo(output);
        }
        output.closeEntry();
    }

    private static String validConfig(String mixinClass, boolean required) {
        return """
                {
                  "required": %s,
                  "minVersion": "0.8.7",
                  "target": "@env(PREINIT)",
                  "compatibilityLevel": "JAVA_25",
                  "package": "com.fadedmods.fjl.mixin",
                  "mixins": ["MixinConfigValidatorTest$%s"],
                  "injectors": {"defaultRequire": 1}
                }
                """.formatted(required, mixinClass);
    }

    private static PluginManifest manifest() {
        return new PluginManifest(
                1,
                "faded.test.mixin",
                "Test Mixin",
                FJLVersion.parse("1.0.0"),
                "",
                List.of("Faded"),
                PluginEnvironment.BOTH,
                FJLVersion.parse("0.2.0"),
                List.of("42.20.*"),
                Map.of("common", List.of("example.Entry")),
                Map.of("common", List.of("test.mixins.json")),
                Map.of("fjl", ">=0.2.0"),
                Map.of(),
                List.of(),
                true,
                true
        );
    }

    static final class Target {
        static void run() {
        }

        static void LoadTexturePack(String name, int flags, String sub) {
        }
    }

    @Mixin(Target.class)
    abstract static class LoadNamedMixin {
        @Inject(
                method = "LoadTexturePack(Ljava/lang/String;ILjava/lang/String;)V",
                at = @At("HEAD"),
                require = 1
        )
        private static void fjl$loadNamed(CallbackInfo callback) {
        }
    }

    @Mixin(Target.class)
    abstract static class ValidMixin {
        @Inject(method = "run()V", at = @At("HEAD"), require = 1)
        private static void fjl$valid(CallbackInfo callback) {
        }
    }

    @Mixin(Target.class)
    abstract static class InexactMixin {
        @Inject(method = "run", at = @At("HEAD"), require = 1)
        private static void fjl$inexact(CallbackInfo callback) {
        }
    }

    @Mixin(Target.class)
    abstract static class MissingInvokeMixin {
        @Inject(
                method = "run()V",
                at = @At(value = "INVOKE", target = "Ljava/lang/String;length()I", ordinal = 0),
                require = 1
        )
        private static void fjl$missingInvoke(CallbackInfo callback) {
        }
    }

    @Mixin(Target.class)
    abstract static class AbsentMethodMixin {
        @Inject(method = "absent()V", at = @At("HEAD"), require = 1)
        private static void fjl$absent(CallbackInfo callback) {
        }
    }

    private static final class RecordingLogger implements FJLLogger {
        int infos;
        int warnings;
        @Override public void trace(String message) { }
        @Override public void debug(String message) { }
        @Override public void info(String message) { infos++; }
        @Override public void warn(String message) { warnings++; }
        @Override public void error(String message) { }
        @Override public void error(String message, Throwable cause) { }
        @Override public void warn(String message, Throwable cause) { warnings++; }
        @Override public FJLLogger getChild(String name) { return this; }
    }

    @Mixin(targets = "missing.fjl.Target")
    abstract static class MissingTargetMixin {
        @Inject(method = "run()V", at = @At("HEAD"), require = 1)
        private static void fjl$missing(CallbackInfo callback) {
        }
    }

    private static final class TestLogger implements FJLLogger {
        @Override public void trace(String message) { }
        @Override public void debug(String message) { }
        @Override public void info(String message) { }
        @Override public void warn(String message) { }
        @Override public void error(String message) { }
        @Override public void error(String message, Throwable cause) { }
        @Override public void warn(String message, Throwable cause) { }
        @Override public FJLLogger getChild(String name) { return this; }
    }
}
