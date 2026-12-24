plugins {
    `java-library`
}

// API targets Java 17 bytecode so plugins can stay portable when not
// compiling directly against Project Zomboid Build 42 (Java 25) classes.
tasks.withType<JavaCompile>().configureEach {
    options.release.set(17)
}

java {
    toolchain {
        languageVersion.set(JavaLanguageVersion.of(25))
    }
}

