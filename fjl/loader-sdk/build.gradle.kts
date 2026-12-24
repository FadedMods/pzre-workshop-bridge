plugins {
    `java-library`
}

dependencies {
    api(project(":loader-api"))
}

// SDK module ships API + helper utilities for plugin authors.
// Copy docs/templates/plugin-build.gradle.kts for a ready-made Gradle build.

